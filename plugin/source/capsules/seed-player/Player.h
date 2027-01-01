#pragma once

#include "../../engine/HostTime.h"
#include "BeatFile.h"
#include <span>

// Plays the set in the host's time: each beat whole, then the next, and silence after the last. Every beat has its own kit.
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
    struct Asked
    {
        int beat = -1;                          // pressed in this block: play it from its top, from the next quarter note. -1 for none
        std::array<bool, laneCount> out {};
    };
    struct Place
    {
        int beat = 0, bar = 0;
        bool over = false;                      // after the set's last bar
    };

    void prepare (double rate, const Set* toPlay) noexcept
    {
        sampleRate = rate;
        set = toPlay;
        now = was = {};
        cut = -1.0e9;
        playing = false;
        kit = -1;
        held.fill (0);
        stopped = 0;
        setups = 0;
        levelsIn.fill (-1);
        shown = {};
        stepNow = -1;
    }

    void run (const engine::HostTime& time, const Asked& asked, int samples) noexcept
    {
        count = 0;
        if (set == nullptr || set->state != Set::ready || samples < 1)
            return;
        const bool goes = time.playing && time.bpm && *time.bpm > 0.0 && time.beats;
        if (goes)
            play (*time.beats, *time.bpm / 60.0 / sampleRate, asked, samples);
        else
            rest (asked, samples);
        for (std::size_t d = 0; d < held.size(); ++d)
            if (held[d] > 0)
            {
                if (held[d] <= samples)
                    release (static_cast<int> (d), held[d] - 1);
                else
                    held[d] -= samples;
            }
        for (std::size_t i = 0; i < levelsIn.size(); ++i)
            if (levelsIn[i] >= 0)
            {
                const bool due = levelsIn[i] < samples;
                if (due)
                    sendLevels (levelsIn[i], i % 2 == 0 ? nudge : 0);
                levelsIn[i] = due ? -1 : levelsIn[i] - samples;
            }
        playing = goes;
        // In time order; what was added first stays first. By hand, as a library sort can ask for memory.
        for (int i = 1; i < count; ++i)
            for (int j = i; j > 0 && sent[static_cast<std::size_t> (j)].at < sent[static_cast<std::size_t> (j - 1)].at; --j)
                std::swap (sent[static_cast<std::size_t> (j)], sent[static_cast<std::size_t> (j - 1)]);
    }

    std::span<const Message> messages() const noexcept { return { sent.data(), static_cast<std::size_t> (count) }; }
    bool isPlaying() const noexcept { return playing; }
    Place place() const noexcept { return shown; }
    int step() const noexcept { return stepNow; }   // 0 to 15, or -1 when nothing plays
    int kitNow() const noexcept { return kit; }     // the kit it last asked for, counted from 0, or -1

private:
    static constexpr double lead = 0.030;       // seconds before a beat's first hit that its kit is asked for
    static constexpr double shortNote = 0.040;
    static constexpr int nudge = 10;            // the machine passes over a level it thinks it has, so each goes out this much off first
    struct Start
    {
        int beat = 0;
        long bar = 0;   // the host bar its first bar is on
    };

    // What a host bar holds: the beat that started there, or the one after it once that has been played, and so on.
    Place placeOf (const Start& s, long hostBar) const noexcept
    {
        Place p { s.beat, 0, false };
        auto n = hostBar - s.bar;
        for (; p.beat < static_cast<int> (set->beats.size()); ++p.beat)
        {
            const auto bars = static_cast<long> (set->beats[static_cast<std::size_t> (p.beat)].bars.size());
            if (n < bars)
            {
                p.bar = static_cast<int> (std::max (0L, n));
                return p;
            }
            n -= bars;
        }
        return { static_cast<int> (set->beats.size()) - 1, 0, true };
    }
    Place at (double beats) const noexcept { return placeOf (beats < cut ? was : now, static_cast<long> (std::floor (beats / 4.0 + 1.0e-9))); }

    void rest (const Asked& asked, int samples) noexcept
    {
        if (playing)
        {
            letGo();
            // Play starts the beat it was stopped in again, from its top. After the last one, the set.
            now = { shown.over ? 0 : shown.beat, 0 };
            levelsIn.fill (-1);
            stopped = 0;
            setups = 2;
            // The kit is on already, and a fader moved by hand is left as it is. Only another beat's has to be chosen.
            if (kit != kitOf (now.beat))
                chooseKit (now.beat, 0);
        }
        if (asked.beat >= 0 && asked.beat < static_cast<int> (set->beats.size()))
        {
            now = { asked.beat, 0 };
            chooseKit (now.beat, 0);
        }
        shown = { now.beat, 0, false };
        stepNow = -1;
        // Once loaded, the kit goes out after a second, and again at four: a host may not have its ports open at once.
        stopped += samples;
        if (setups < 2 && stopped >= static_cast<long> ((setups == 0 ? 1.0 : 4.0) * sampleRate))
        {
            chooseKit (now.beat, 0);
            ++setups;
        }
    }

    void play (double beat, double each, const Asked& asked, int samples) noexcept
    {
        // A block starts where the last one ended, whatever the host's rounding, so no hit is lost or played twice.
        const bool follows = playing && std::abs (beat - next) < 0.01;
        const auto from = follows ? next : beat - 1.0e-6;
        const auto end = beat + samples * each;
        next = end;
        if (! follows)
        {
            letGo();
            firstBar = static_cast<long> (std::ceil (beat / 4.0 - 1.0e-4));
            // Play: from the beat's top. The host jumped: on with the track, from the next bar line.
            if (shown.over)
                now = { 0, firstBar };
            else
                now = { shown.beat, firstBar - shown.bar - (playing && stepNow >= 0 ? 1 : 0) };
            was = now;
            cut = -1.0e9;
        }
        if (asked.beat >= 0 && asked.beat < static_cast<int> (set->beats.size()))
        {
            if (from >= cut)
                was = now;
            cut = std::max (std::ceil (from + (lead + 0.015) * sampleRate * each), static_cast<double> (firstBar) * 4.0);
            now = { asked.beat, static_cast<long> (std::floor (cut / 4.0 + 1.0e-9)) };
        }

        // The kit for what comes next, a little ahead. One that is late goes out at once.
        const auto ahead = lead * sampleRate * each;
        const auto soon = at (std::max (end + ahead, static_cast<double> (firstBar) * 4.0));
        if (! soon.over && kitOf (soon.beat) != kit)
        {
            // The first sample from which the change is within reach.
            int when = 0;
            for (int high = samples - 1; when < high;)
            {
                const int middle = (when + high) / 2;
                if (at (beat + middle * each + ahead).beat == soon.beat)
                    high = middle;
                else
                    when = middle + 1;
            }
            chooseKit (soon.beat, when);
        }

        // A hit can be early for its bar, or late enough to be in the next.
        const auto here = static_cast<long> (std::floor (from / 4.0));
        const auto last = static_cast<long> (std::floor (end / 4.0)) + 1;
        for (const bool old : { true, false })
            for (auto b = std::max (here - 1, firstBar); b <= last; ++b)
            {
                const auto p = placeOf (old ? was : now, b);
                if (p.over || b < (old ? was : now).bar)
                    continue;
                const auto& playsBeat = set->beats[static_cast<std::size_t> (p.beat)];
                for (const auto& hit : playsBeat.bars[static_cast<std::size_t> (p.bar)])
                {
                    const auto line = static_cast<double> (b) * 4.0;
                    // The bar after a change can't have a hit before it, so an early one there is on the line.
                    const bool first = b == firstBar || p.bar == 0;
                    const auto when = first ? std::max (line, line + hit.step / 4.0) : line + hit.step / 4.0;
                    if (when < from || when >= end || (when < cut) != old)
                        continue;
                    if (isOut (asked, playsBeat, hit.lane))
                        continue;
                    strike (hit, std::clamp (static_cast<int> (std::lround ((when - beat) / each)), 0, samples - 1), each);
                }
            }

        const auto p = at (from + 1.0e-6);
        if (here >= firstBar)
            shown = p;
        stepNow = here < firstBar || p.over ? -1 : std::clamp (static_cast<int> ((from - static_cast<double> (here) * 4.0) * 4.0 + 1.0e-4), 0, 15);
    }

    static bool isOut (const Asked& asked, const Beat& beat, int lane) noexcept
    {
        const auto l = static_cast<std::size_t> (lane);
        const auto group = laneGroups[l];
        return asked.out[static_cast<std::size_t> (group)] || (beat.extra[l] && asked.out[l]);
    }

    int kitOf (int beat) const noexcept { return set->beats[static_cast<std::size_t> (beat)].kit - 1; }   // counted from 0, as it is sent

    void chooseKit (int beat, int atSample) noexcept
    {
        kit = kitOf (beat);
        levelsFor = beat;
        add (atSample, 0xc0 | tr6s::channel, kit, -1);
        // A kit brings the machine's own faders back. So the levels follow it, and twice more once it must have loaded.
        static constexpr std::array after { 0.010, 0.012, 0.300, 0.302, 1.000, 1.002 };
        for (std::size_t i = 0; i < after.size(); ++i)
            levelsIn[i] = atSample + static_cast<int> (after[i] * sampleRate);
    }

    void sendLevels (int atSample, int off) noexcept
    {
        const auto& levels = set->beats[static_cast<std::size_t> (levelsFor)].levels;
        for (std::size_t d = 0; d < levels.size(); ++d)
            if (levels[d] >= 0)
                add (atSample, 0xb0 | tr6s::channel, tr6s::drums[d].level, levels[d] + off > 127 ? levels[d] - off : levels[d] + off);
    }

    void strike (const Hit& hit, int atSample, double each) noexcept
    {
        auto& left = held[static_cast<std::size_t> (hit.drum)];
        if (left > 0)
            release (hit.drum, std::min (left - 1, atSample));
        add (atSample, 0x90 | tr6s::channel, tr6s::drums[static_cast<std::size_t> (hit.drum)].note, hit.velocity);
        left = atSample + 1 + static_cast<int> (std::min (shortNote * sampleRate, 0.1 / each));
    }
    void release (int drum, int atSample) noexcept
    {
        add (atSample, 0x80 | tr6s::channel, tr6s::drums[static_cast<std::size_t> (drum)].note, 0);
        held[static_cast<std::size_t> (drum)] = 0;
    }
    void letGo() noexcept
    {
        for (std::size_t d = 0; d < held.size(); ++d)
            if (held[d] > 0)
                release (static_cast<int> (d), 0);
    }
    void add (int atSample, int status, int first, int second) noexcept
    {
        if (count < static_cast<int> (sent.size()))
            sent[static_cast<std::size_t> (count++)] = { atSample, { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (first), static_cast<std::uint8_t> (std::max (0, second)) }, second < 0 ? 2 : 3 };
    }

    const Set* set = nullptr;
    double sampleRate = 48000.0;
    double next = 0.0;             // the beat the last block ended on
    Start now, was;                // what plays from `cut` on, and before it
    double cut = -1.0e9;
    long firstBar = 0;             // nothing plays from a bar before this one
    Place shown;
    int stepNow = -1, kit = -1, levelsFor = 0;
    std::array<int, 6> levelsIn {};
    long stopped = 0;
    int setups = 0;
    bool playing = false;
    std::array<int, tr6s::drums.size()> held {};   // samples until each is let go, from the block's start, plus one; 0 is not held
    std::array<Message, 512> sent {};
    int count = 0;
};
}
