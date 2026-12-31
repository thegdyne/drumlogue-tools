#pragma once

#include "../../engine/HostTime.h"
#include "BeatFile.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>

// Plays the drumlogue from a Set in the host's time: its tempo, its bars (four quarter notes each), its play and stop.
// It makes up one bar at a time, from what is asked for kick, snare and hats: which beat, how busy, how much accent, in or
// out. Every pattern is bars of a track (Patterns.h). The host's bars count round in sixteens, with a fill on 8 and on 16.
// Started or moved to inside a bar, it comes in on the next one. It allocates nothing.
//
// A bar is settled just before it starts, so what is asked for lands on the next bar line. The knobs move at once.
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

    // What is asked for. Of a row (kick, snare, hats): the beat's place in the set; how busy, 1 to 6, or 0 for what the
    // track plays most; accents, where 50 is the track's own and 0 is every hit the same. Level, tune and decay: 50 is the
    // set's own, 0 and 100 the ends of the knob.
    struct Row
    {
        int beat = 0, busy = 0;
        bool out = false;
        float accents = 50.0f;
        std::array<float, 3> sound { 50.0f, 50.0f, 50.0f };
    };
    // The fills: 0 none, 1 the kick's own beat's, from 2 the set's list. The two buttons work when they go down.
    struct Asked
    {
        std::array<Row, 3> rows {};
        std::array<int, 2> fills { 1, 1 };   // on 8, on 16
        bool fillNow = false, build = false;
    };

    // One row of one bar: whose, which pattern (its place in the ladder), and the bar of the track it is.
    struct Playing
    {
        int beat = 0, busy = 0, bar = -1, loudest = 0;
        bool out = false;
        float accents = 50.0f;
    };
    struct Plan
    {
        std::array<Playing, 3> rows {};
        int place = 0;                         // 1 to 16
        int fillBeat = -1, fill = -1;          // the fill's beat, and which of its own; -1 for none
        int building = 0;                      // bars until it lands
    };

    void prepare (double rate, const Set* toPlay) noexcept
    {
        sampleRate = rate;
        set = toPlay;
        plans = {};
        shown = nullptr;
        building = buildAsked = fillAsked = landed = false;
        fillDown = buildDown = true;   // held down now isn't a press
        known.fill (-1);
        inMiddle = 0;
        since = 0;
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
        for (auto& row : now.rows)
            row.beat = std::clamp (row.beat, 0, static_cast<int> (set->beats.size()) - 1);
        if (now.fillNow && !fillDown)
            fillAsked = !fillAsked;
        if (now.build && !buildDown)
        {
            const bool off = building || buildAsked;
            building = false;
            buildAsked = !off;
        }
        fillDown = now.fillNow;
        buildDown = now.build;
        asked = now;
        const bool goes = time.playing && time.bpm && *time.bpm > 0.0 && time.beats;
        if (goes)
            play (*time.beats, *time.bpm / 60.0 / sampleRate, samples);
        else
            rest (samples);
        turnKnobs (samples);
        playing = goes;
    }

    std::span<const Message> messages() const noexcept { return { sent.data(), static_cast<std::size_t> (count) }; }
    bool isPlaying() const noexcept { return playing; }
    bool isSetUp() const noexcept { return setups > 0; }
    // What is playing in this bar, or nothing.
    const Plan* now() const noexcept { return shown; }
    int step() const noexcept { return shown != nullptr ? stepNow : -1; }
    bool fillIsNext() const noexcept { return fillAsked; }
    bool buildIsNext() const noexcept { return buildAsked; }
    // True once after a build has landed: every drum is in again, so the buttons should say so.
    bool takeLanding() noexcept { return std::exchange (landed, false); }

    // The bar of the track that a row would play, stopped: the first of what is asked for.
    Playing preview (int row) const noexcept { return choose (asked.rows[static_cast<std::size_t> (row)], row, 0, 0.0); }
    static int accented (int level, int loudest, float accents) noexcept
    {
        return std::clamp (static_cast<int> (std::floor (loudest - (loudest - level) * (static_cast<double> (accents) / 50.0) + 0.5)), 8, 127);
    }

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
            building = buildAsked = fillAsked = false;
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
            building = false;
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
            for (std::size_t row = 0; row < 3; ++row)
            {
                const auto& plays = planOf (b).rows[row];
                if (plays.out || plays.bar < 0)
                    continue;
                for (const auto& hit : set->beats[static_cast<std::size_t> (plays.beat)].bars[static_cast<std::size_t> (plays.bar)])
                {
                    if (hit.group != 1 << row)
                        continue;
                    const auto when = static_cast<double> (b) * 4.0 + hit.step / 4.0;
                    // The first bar's early hits can't be before the start, so they are on it.
                    const bool due = when >= from ? when < end : !follows && b == firstBar;
                    if (!due)
                        continue;
                    const auto at = std::clamp (static_cast<int> (std::lround ((when - beat) / each)), 0, samples - 1);
                    if (at >= quiet)
                        strike (hit, accented (hit.level, plays.loudest, plays.accents), at);
                }
            }
        quiet = std::max (0, quiet - samples);
        shown = here < firstBar ? nullptr : &planOf (here);
        stepNow = std::clamp (static_cast<int> ((from - static_cast<double> (here) * 4.0) * 4.0), 0, 15);

        for (int part = 0; part < drums; ++part)
            if (auto& left = held[static_cast<std::size_t> (part)]; left > 0)
            {
                if (left <= samples)
                    release (part, left - 1);
                else
                    left -= samples;
            }
    }

    // The last few are kept, for the late hits of the bar before.
    Plan& planOf (long hostBar) noexcept { return plans[static_cast<std::size_t> (((hostBar % 4) + 4) % 4)]; }

    // A row's pattern: odd says which of its two bars, climb how far to go from there to the busiest (0 to 1).
    Playing choose (const Row& row, int which, int odd, double climb) const noexcept
    {
        const auto& beat = set->beats[static_cast<std::size_t> (row.beat)];
        const auto& ladder = beat.ladders[static_cast<std::size_t> (which)];
        Playing p { row.beat, 0, -1, 0, row.out, row.accents };
        if (ladder.empty())
            return p;
        const auto top = static_cast<int> (ladder.size()) - 1;
        p.busy = row.busy == 0 ? beat.usual[static_cast<std::size_t> (which)] : std::min (row.busy - 1, top);
        p.busy = static_cast<int> (std::floor (p.busy + (top - p.busy) * climb + 0.5));
        p.bar = ladder[static_cast<std::size_t> (p.busy)].bars[static_cast<std::size_t> (odd)];
        return p;
    }

    void plan (long hostBar) noexcept
    {
        auto& p = planOf (hostBar);
        p = {};
        const auto inSixteen = [] (long b) { return static_cast<int> (((b % 16) + 16) % 16); };
        p.place = inSixteen (hostBar) + 1;
        if (std::exchange (buildAsked, false))
        {
            // It climbs to a bar line after 8 or 16, for two bars at least.
            building = true;
            buildFrom = hostBar;
            buildTo = hostBar + 2;
            while (inSixteen (buildTo) % 8 != 0)
                ++buildTo;
        }
        if (building && hostBar >= buildTo)
        {
            building = false;
            landed = true;
            for (auto& row : asked.rows)
                row.out = false;   // everything lands on the 1
        }
        p.building = building ? static_cast<int> (buildTo - hostBar) : 0;
        const auto climb = building ? static_cast<double> (hostBar - buildFrom + 1) / static_cast<double> (buildTo - buildFrom) : 0.0;

        Set::Fill fill { -1, -1 };
        const auto take = [&] (std::size_t slot) {
            const auto choice = asked.fills[slot];
            const auto& own = set->beats[static_cast<std::size_t> (asked.rows[0].beat)].fills;
            if (choice == 1 && !own.empty())
                fill = { asked.rows[0].beat, slot == 0 ? own.front() : own.back() };
            if (choice > 1 && choice - 2 < static_cast<int> (set->fills.size()))
                fill = set->fills[static_cast<std::size_t> (choice - 2)];
        };
        if (std::exchange (fillAsked, false))
        {
            take (0);
            if (fill.bar < 0)
                take (1);
        }
        else if (p.place == 8 || p.place == 16)
            take (p.place == 8 ? 0 : 1);
        if (p.building == 1)
            take (1);
        if (fill.bar >= 0)
        {
            const auto& all = set->beats[static_cast<std::size_t> (fill.beat)].fills;
            p.fillBeat = fill.beat;
            p.fill = static_cast<int> (std::find (all.begin(), all.end(), fill.bar) - all.begin());
        }

        for (int row = 0; row < 3; ++row)
        {
            auto& plays = p.rows[static_cast<std::size_t> (row)];
            plays = choose (asked.rows[static_cast<std::size_t> (row)], row, inSixteen (hostBar) % 2, row == 0 ? 0.0 : climb);
            if (building && row == 0)
                plays.out = true;
            if (building && row == 2)
                plays.out = false;   // the hats carry it
            if (fill.bar >= 0)
            {
                plays.beat = fill.beat;
                plays.bar = fill.bar;
            }
            if (plays.bar >= 0)
                for (const auto& hit : set->beats[static_cast<std::size_t> (plays.beat)].bars[static_cast<std::size_t> (plays.bar)])
                    if (hit.group == 1 << row)
                        plays.loudest = std::max (plays.loudest, hit.level);
        }
    }

    // The knobs of a row: level, tune, decay, for each of its drums. The first drum's are always turned; the others only
    // if the set has a value to start from.
    struct Knob
    {
        int row, sound, part, cc;
        bool first;
    };
    static constexpr std::array<Knob, 14> knobs { {
        { 0, 0, 0, 7, true }, { 0, 1, 0, 20, true }, { 0, 2, 0, 23, true },
        { 1, 0, 1, 7, true }, { 1, 1, 1, 25, true }, { 1, 2, 1, 28, true }, { 1, 0, 2, 7, false }, { 1, 0, 6, 7, false },
        { 2, 0, 4, 7, true }, { 2, 1, 4, 61, true }, { 2, 2, 4, 62, true }, { 2, 0, 5, 7, false }, { 2, 1, 5, 80, false }, { 2, 2, 5, 81, false },
    } };

    int ofTheSet (const Knob& knob) const noexcept
    {
        int value = -1;
        for (const auto& turn : set->turns)
            if (turn.channel == partOf (knob.part).channel && turn.cc == knob.cc)
                value = turn.value;
        return value;
    }

    // Where a knob should be, or -1 to leave it: in the middle, one the set doesn't have is the kit's own, which MIDI
    // can't read.
    int wantedOf (const Knob& knob) const noexcept
    {
        const auto at = static_cast<double> (asked.rows[static_cast<std::size_t> (knob.row)].sound[static_cast<std::size_t> (knob.sound)]);
        const auto own = ofTheSet (knob);
        const bool middle = std::abs (at - 50.0) < 0.5;
        if (own < 0)
            return middle || !knob.first ? -1 : static_cast<int> (std::lround (at * 1.27));
        return middle ? own : static_cast<int> (std::lround (at < 50.0 ? own * at / 50.0 : own + (127 - own) * (at - 50.0) / 50.0));
    }

    // Not before the kit is loaded, as that puts every knob back, and at most a hundred times a second.
    void turnKnobs (int samples) noexcept
    {
        since += samples;
        if (setups == 0 || since < static_cast<int> (sampleRate / 100.0))
            return;
        // A knob back in the middle that the set has no value for: only loading the kit again puts it back. The same kit cuts
        // nothing that is ringing (measured). Not while a knob is only passing through the middle.
        bool lost = false;
        for (std::size_t i = 0; i < knobs.size(); ++i)
            lost = lost || (wantedOf (knobs[i]) < 0 && known[i] >= 0);
        inMiddle = lost ? inMiddle + since : 0;
        since = 0;
        if (inMiddle > static_cast<int> (sampleRate * 0.15))
        {
            inMiddle = 0;
            loadKit (samples - 1);
        }
        for (std::size_t i = 0; i < knobs.size(); ++i)
            if (const auto value = wantedOf (knobs[i]); value >= 0 && value != known[i])
            {
                add (samples - 1, 0xb0 | partOf (knobs[i].part).channel, knobs[i].cc, value);
                known[i] = value;
            }
    }

    static const drumlogue::Part& partOf (int index) noexcept { return drumlogue::parts[static_cast<std::size_t> (index)]; }

    void strike (const Hit& hit, int level, int at) noexcept
    {
        auto& left = held[static_cast<std::size_t> (hit.part)];
        if (left > 0)
            release (hit.part, std::min (left - 1, at));
        add (at, 0x90 | partOf (hit.part).channel, partOf (hit.part).note, level);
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
        loadKit (at);
        ++setups;
    }

    void loadKit (int at) noexcept
    {
        add (at, 0xc0, set->program, -1);
        for (const auto& turn : set->turns)
            add (at, 0xb0 | turn.channel, turn.cc, turn.value);
        for (std::size_t i = 0; i < knobs.size(); ++i)
            known[i] = ofTheSet (knobs[i]);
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
    long buildFrom = 0, buildTo = 0;     // the bars a build starts and lands on
    bool building = false, buildAsked = false, fillAsked = false, landed = false, fillDown = true, buildDown = true;
    std::array<int, knobs.size()> known {};   // where each knob was last put, or -1
    int since = 0, stepNow = 0;
    int inMiddle = 0;                    // samples that a knob has waited for the kit's own value
    long stopped = 0;                    // samples since it stopped
    int setups = 0, wanted = 2;          // since then: how many setups went out, and how many should
    int quiet = 0;
    bool playing = false;
    std::array<int, channels> held {};   // samples until each part is let go, from the block's start, plus one; 0 is not held
    std::array<Message, 1024> sent {};
    int count = 0;
};
}
