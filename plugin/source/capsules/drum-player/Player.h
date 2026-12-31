#pragma once

#include "../../engine/HostTime.h"
#include "BeatFile.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

// Plays a Set on the drumlogue in the host's time: its tempo, its bars (four quarter notes each), its play and stop.
// From play or a jump, every bar of the host's song has its bar of the beat, so a beat played from bar 1 is what the
// drumlogue tool's `set` plays. Started or moved to inside a bar, it comes in on the next one. It allocates nothing.
//
// Which beat, and which drums are out, is settled just before each bar, so a change lands on the next bar line. A beat
// switched to starts at its first full bar.
//
// The setup (the program, then its knobs) goes out only while the host is stopped, as a program change cuts ringing drums:
// a second after loading, once more in case the drumlogue's port wasn't open yet, and after every stop.
namespace capsule
{
class Player
{
public:
    struct Message
    {
        int at = 0;   // the sample in the block
        std::array<std::uint8_t, 3> bytes {};
        int size = 0;
    };

    // What is asked for: a place in the set, and the groups that are out (Group's bits).
    struct Asked
    {
        int beat = 0, out = 0;
    };

    void prepare (double rate, const Set* toPlay) noexcept
    {
        sampleRate = rate;
        set = toPlay;
        plans = {};
        shown = nullptr;
        playing = false;
        held = {};
        stopped = 0;
        setups = 0;
        wanted = 2;
    }

    // One block. The messages are in the order to send them for each sample.
    void run (const engine::HostTime& time, Asked now, int samples) noexcept
    {
        count = 0;
        if (set == nullptr || set->state != Set::ready || samples < 1)
            return;
        asked = { std::clamp (now.beat, 0, static_cast<int> (set->beats.size()) - 1), now.out };
        const bool goes = time.playing && time.bpm && *time.bpm > 0.0 && time.beats;
        if (goes)
            play (*time.beats, *time.bpm / 60.0 / sampleRate, samples);
        else
            rest (samples);
        playing = goes;
    }

    std::span<const Message> messages() const noexcept { return { sent.data(), static_cast<std::size_t> (count) }; }
    bool isPlaying() const noexcept { return playing; }
    bool isSetUp() const noexcept { return setups > 0; }
    // What is playing in this bar: the beat's place in the set, its bar (from 0), and the groups out. -1, -1, 0 if nothing is.
    int beatNow() const noexcept { return shown != nullptr ? shown->beat : -1; }
    int beatBar() const noexcept { return shown != nullptr ? shown->beatBar : -1; }
    int outNow() const noexcept { return shown != nullptr ? shown->out : 0; }

private:
    static constexpr double shortNote = 0.05;   // seconds until a drum is let go
    static constexpr int kitTime = 60;          // ms a kit is given before a hit
    static constexpr int drums = 11, channels = 16;

    void rest (int samples) noexcept
    {
        if (playing)
        {
            letGo (0);
            stopped = 0;
            setups = 0;
            wanted = 1;
        }
        shown = nullptr;
        stopped += samples;
        if (setups < wanted && stopped >= static_cast<long> ((setups == 0 ? 1.0 : 4.0) * sampleRate))
            setUp (0);
    }

    void play (double beat, double each, int samples) noexcept
    {
        // A block starts where the last one ended, whatever the host's rounding, so no hit is lost or played twice.
        const bool follows = playing && std::abs (beat - next) < 0.01;
        const auto from = follows ? next : beat - 1.0e-6;
        const auto end = beat + samples * each;
        next = end;
        if (!follows)
        {
            letGo (0);
            firstBar = static_cast<long> (std::ceil (beat / 4.0 - 1.0e-4));
            planned = firstBar - 1;
            anchor = 0;
            quiet = 0;
            if (setups == 0)
            {
                setUp (0);
                quiet = static_cast<int> (kitTime * sampleRate / 1000.0);
            }
        }

        // Half a step before the line, or sooner if the set has a hit that is earlier than that.
        const auto lead = std::max (0.5, 0.01 - set->earliest) / 4.0;
        for (const auto upTo = static_cast<long> (std::floor ((end + lead) / 4.0)); planned < upTo;)
            plan (++planned);

        // A hit can be early for its bar, or late enough to be in the next.
        const auto here = static_cast<long> (std::floor (from / 4.0));
        const auto last = static_cast<long> (std::floor (end / 4.0)) + 1;
        for (auto b = std::max (here - 1, firstBar); b <= std::min (last, planned); ++b)
        {
            const auto& bar = planOf (b);
            for (const auto& hit : beatOf (bar).bars[static_cast<std::size_t> (bar.beatBar)])
            {
                if ((hit.group & bar.out) != 0)
                    continue;
                const auto when = static_cast<double> (b) * 4.0 + hit.step / 4.0;
                // The first bar's early hits can't be before the start, so they are on it.
                const bool now = when >= from ? when < end : !follows && b == firstBar;
                if (!now)
                    continue;
                const auto at = std::clamp (static_cast<int> (std::lround ((when - beat) / each)), 0, samples - 1);
                if (at >= quiet)
                    strike (hit, at);
            }
        }
        quiet = std::max (0, quiet - samples);
        shown = here < firstBar ? nullptr : &planOf (here);

        for (int part = 0; part < drums; ++part)
            if (auto& left = held[static_cast<std::size_t> (part)]; left > 0)
            {
                if (left <= samples)
                    release (part, left - 1);
                else
                    left -= samples;
            }
    }

    // One bar of the host's song: what plays in it.
    struct Plan
    {
        int beat = 0, beatBar = 0, out = 0;
    };

    // The last few are kept, for the late hits of the bar before.
    Plan& planOf (long hostBar) noexcept { return plans[static_cast<std::size_t> (((hostBar % 4) + 4) % 4)]; }
    const Beat& beatOf (const Plan& p) const noexcept { return set->beats[static_cast<std::size_t> (p.beat)]; }

    void plan (long hostBar) noexcept
    {
        if (hostBar > firstBar && planOf (hostBar - 1).beat != asked.beat)
            anchor = hostBar;
        planOf (hostBar) = { asked.beat, set->beats[static_cast<std::size_t> (asked.beat)].barAfter (hostBar - anchor), asked.out };
    }

    static const drumlogue::Part& partOf (int index) noexcept { return drumlogue::parts[static_cast<std::size_t> (index)]; }

    void strike (const Hit& hit, int at) noexcept
    {
        auto& left = held[static_cast<std::size_t> (hit.part)];
        if (left > 0)
            release (hit.part, std::min (left - 1, at));
        add (at, 0x90 | partOf (hit.part).channel, partOf (hit.part).note, hit.level);
        left = at + 1 + static_cast<int> (shortNote * sampleRate);
    }

    void release (int part, int at) noexcept
    {
        add (at, 0x80 | partOf (part).channel, partOf (part).note, 0);
        held[static_cast<std::size_t> (part)] = 0;
    }

    void letGo (int at) noexcept
    {
        for (int part = 0; part < drums; ++part)
            if (held[static_cast<std::size_t> (part)] > 0)
                release (part, at);
    }

    // As the tool's set_up: every drum silenced, the program, then the knobs.
    void setUp (int at) noexcept
    {
        letGo (at);
        for (int part = 0; part < drums; ++part)
        {
            add (at, 0xb0 | partOf (part).channel, 120, 0);
            add (at, 0xb0 | partOf (part).channel, 123, 0);
        }
        add (at, 0xc0, set->program, -1);
        for (const auto& turn : set->turns)
            add (at, 0xb0 | turn.channel, turn.cc, turn.value);
        ++setups;
    }

    void add (int at, int status, int first, int second) noexcept
    {
        if (count < static_cast<int> (sent.size()))
            sent[static_cast<std::size_t> (count++)] = { at, { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (first), static_cast<std::uint8_t> (std::max (0, second)) }, second < 0 ? 2 : 3 };
    }

    const Set* set = nullptr;
    Asked asked;
    std::array<Plan, 4> plans {};
    const Plan* shown = nullptr;
    double sampleRate = 48000.0;
    double next = 0.0;                   // the beat the last block ended on
    long firstBar = 0;                   // nothing plays from a bar before this one
    long planned = -1;                   // the last bar that is settled
    long anchor = 0;                     // the bar the beat came in on
    long stopped = 0;                    // samples since it stopped
    int setups = 0, wanted = 2;          // since then: how many setups went out, and how many should
    int quiet = 0;
    bool playing = false;
    std::array<int, channels> held {};   // samples until each part is let go, from the block's start, plus one; 0 is not held
    std::array<Message, 1024> sent {};
    int count = 0;
};
}
