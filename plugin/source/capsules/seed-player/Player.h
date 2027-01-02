#pragma once

#include "../../engine/HostTime.h"
#include "Jam.h"
#include <limits>
#include <span>

// Plays the set in the host's time: each beat whole, then the next, and silence after the last. Every beat has its own kit. What is
// pressed comes in on the next step or quarter note, as on the page (sketch/, nextPlace and change).
//
// Just before each bar it also says where the track is, for other plugins (SamplePLYR): a note on channel 15, the beat's number, then one on
// channel 16, the bar from 0, with its 128s in the velocity from 1. Nothing in a loop, in a breakdown or after the set: the track is waiting. The TR-6S listens on 10 only.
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
        int beat = -1;                          // pressed in this block: play it from its top. -1 for none
        bool roll = false, breakdown = false;   // pressed in this block
        bool loop = false;
        std::array<bool, laneCount> out {};
        double energy = 0.5, accents = 0.5;     // 0 to 1. Halfway is as the track
        int rollSize = 2, breakdownBars = 16;
    };
    struct Place
    {
        int beat = 0, bar = 0;
        bool over = false;                      // after the set's last bar
        int left = 0, length = 0;               // in a breakdown: bars to the drop, of how many
        bool rolling = false;                   // one by hand, now or at the end of the next bar
    };

    void prepare (double rate, const Set* toPlay) noexcept
    {
        sampleRate = rate;
        set = toPlay;
        jam.load (toPlay);
        playing = false;
        kit = dressing = -1;
        held.fill (0);
        stopped = 0;
        setups = 0;
        levelsIn.fill (-1);
        marks.fill ({});
        said = none;
        forgetBars();
        show (-1.0);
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
            idle (asked, samples);
        for (std::size_t d = 0; d < held.size(); ++d)
            if (held[d] > 0)
            {
                if (held[d] <= samples)
                    release (static_cast<int> (d), held[d] - 1);
                else
                    held[d] -= samples;
            }
        for (auto& m : marks)
            if (m.left > 0)
            {
                if (m.left <= samples)
                    endMark (m, m.left - 1);
                else
                    m.left -= samples;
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
            for (int j = i; j > 0 && sent[index (j)].at < sent[index (j - 1)].at; --j)
                std::swap (sent[index (j)], sent[index (j - 1)]);
    }

    std::span<const Message> messages() const noexcept { return { sent.data(), index (count) }; }
    bool isPlaying() const noexcept { return playing; }
    bool isLoop() const noexcept { return jam.isLoop(); }
    Place place() const noexcept { return shown; }
    int step() const noexcept { return stepNow; }   // 0 to 15, or -1 when nothing plays
    int kitNow() const noexcept { return kit; }     // the kit it last asked for, counted from 0, or -1

private:
    static constexpr double lead = 0.030;       // seconds before a beat's first hit that its kit is asked for
    static constexpr double settle = 0.045;     // seconds ahead that is settled already: a press changes what comes after
    static constexpr double early = 0.145;      // seconds before its line that a bar is made up
    static constexpr double shortNote = 0.040;
    static constexpr int markBeat = 14, markBar = 15;   // channels, counted from 0
    static constexpr double shortMark = 0.005;
    static constexpr long none = std::numeric_limits<long>::min();
    static constexpr int nudge = 10;            // the machine passes over a level it thinks it has, so each goes out this much off first
    struct Spot
    {
        long n = 0;
        int step = 0;
        bool found = false;
    };

    static std::size_t index (long i) noexcept { return static_cast<std::size_t> (i); }
    double lineOf (long n) const noexcept { return static_cast<double> (zero + n) * 4.0; }
    bool isBeat (int beat) const noexcept { return beat >= 0 && beat < static_cast<int> (set->beats.size()); }
    void forgetBars() noexcept
    {
        bars = 0;
        current = -1;
        said = none;
    }

    void idle (const Asked& asked, int samples) noexcept
    {
        if (playing)
        {
            letGo();
            levelsIn.fill (-1);
            dressing = -1;
            forgetBars();
            jam.start();
            stopped = 0;
            setups = 2;
            // The kit is on already, and a fader moved by hand is left as it is. Only another beat's has to be chosen.
            if (kit != kitOf (jam.state().beat))
                chooseKit (jam.state().beat, 0);
        }
        turnKnobs (asked);
        if (asked.loop != jam.isLoop())
        {
            jam.follow (! asked.loop);
            jam.arrive (0);
        }
        if (isBeat (asked.beat))
        {
            jam.choose (asked.beat);
            jam.arrive (0);
            chooseKit (asked.beat, 0);
        }
        show (-1.0);
        // Once loaded, the kit goes out after a second, and again at four: a host may not have its ports open at once.
        stopped += samples;
        if (setups < 2 && stopped >= static_cast<long> ((setups == 0 ? 1.0 : 4.0) * sampleRate))
        {
            chooseKit (jam.state().beat, 0);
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
        const auto second = sampleRate * each;   // in quarter notes
        settled = from + settle * second;
        if (! follows)
        {
            // Play starts the beat from its top. Where the host jumps, the track goes on. Both from the next bar line.
            letGo();
            const auto bar = ! playing ? jam.bar : current >= 0 ? current + 1 : bars > 0 ? made[0].n : jam.bar;
            const auto line = static_cast<long> (std::ceil (beat / 4.0 - 1.0e-4));
            if (! jam.over())
                jam.bar = bar;
            zero = line - jam.bar;
            forgetBars();
            dress (jam.state().beat, lineOf (jam.bar));
        }
        press (asked);

        moveOn (from);
        while (bars > 0 && made[0].n < current - 1)
        {
            for (int i = 1; i < bars; ++i)
                made[index (i - 1)] = made[index (i)];
            --bars;
        }
        while (! jam.over() && bars < static_cast<int> (made.size()) && lineOf (jam.bar) < end + early * second)
            if (jam.take (made[index (bars)]))
                ++bars;
        if (jam.isComing())
        {
            auto first = lineOf (jam.comingAt());
            for (int i = 0; i < bars; ++i)
                if (made[index (i)].n == jam.comingAt())
                    for (int h = 0; h < made[index (i)].count; ++h)
                        first = std::min (first, lineOf (made[index (i)].n) + made[index (i)].hits[index (h)].at / 4.0);
            if (first < end + settle * second)
            {
                const auto line = lineOf (jam.comingAt());
                jam.handOver();
                dress (jam.state().beat, line);
            }
        }
        moveOn (from);   // the first bar is made in the block it starts in

        for (int i = 0; i < bars; ++i)
        {
            const auto& bar = made[index (i)];
            // Again in the same bar if another beat has taken it over.
            if (bar.n < current || bar.n < said || (bar.n == said && bar.beat == saidBeat) || lineOf (bar.n) >= end + lead * second)
                continue;
            said = bar.n;
            saidBeat = bar.beat;
            if (bar.left == 0 && bar.track >= 0)
                say (set->beats[index (bar.beat)].number, bar.track, std::clamp (static_cast<int> (std::ceil ((lineOf (bar.n) - lead * second - beat) / each - 1.0e-6)), 0, samples - 1));
        }

        if (dressing >= 0)
        {
            const auto at = static_cast<int> (std::ceil ((dressAt - lead * second - beat) / each - 1.0e-6));
            if (kitOf (dressing) == kit)
                dressing = -1;
            else if (at < samples)
                chooseKit (std::exchange (dressing, -1), std::max (0, at));
        }

        for (;;)   // in time order
        {
            Strike* soonest = nullptr;
            double when = end;
            for (int i = 0; i < bars; ++i)
                for (int h = 0; h < made[index (i)].count; ++h)
                {
                    auto& hit = made[index (i)].hits[index (h)];
                    const auto at = lineOf (made[index (i)].n) + hit.at / 4.0;
                    if (! hit.done && at < when)
                    {
                        when = at;
                        soonest = &hit;
                    }
                }
            if (soonest == nullptr)
                break;
            soonest->done = true;
            if (! isOut (asked, *soonest))
                strike (*soonest, asked.accents, std::clamp (static_cast<int> (std::lround ((when - beat) / each)), 0, samples - 1), each);
        }
        show (from);
    }

    void moveOn (double at) noexcept
    {
        for (int i = 0; i < bars; ++i)
            if (const auto n = made[index (i)].n; n > current && at >= lineOf (n) - 1.0e-5)
                jam.here = current = n;
    }

    void turnKnobs (const Asked& asked) noexcept
    {
        jam.energy = asked.energy;
        jam.roll = asked.rollSize;
        jam.rest = asked.breakdownBars;
    }

    // What has been pressed or turned since the last block
    void press (const Asked& asked) noexcept
    {
        const bool turned = std::abs (jam.energy - asked.energy) > 1.0e-9 || jam.roll != asked.rollSize, longer = jam.rest != asked.breakdownBars;
        turnKnobs (asked);
        if (longer && jam.resting())
        {
            const auto spot = nextSpot (1);
            auto* bar = spot.found ? find (spot.n) : nullptr;
            if (bar == nullptr || bar->hand < 0)   // otherwise it is on its way back already
                jam.relast (bar == nullptr ? jam.bar + 1 : spot.step > 14 ? spot.n + 2 : spot.n + 1);
        }
        if (turned || longer)
            change (1);
        if (jam.over() && settled >= lineOf (jam.bar))
        {
            // The set is over. Only a beat starts it again, on the next bar line
            if (! isBeat (asked.beat))
                return;
            zero = static_cast<long> (std::ceil (settled / 4.0)) - jam.bar;
            forgetBars();
            jam.choose (asked.beat);
            jam.arrive (jam.bar);
            return dress (asked.beat, lineOf (jam.bar));
        }
        if (asked.loop != jam.isLoop())
        {
            jam.follow (! asked.loop);
            change (4);
        }
        if (isBeat (asked.beat))
        {
            jam.choose (asked.beat);
            change (4);
        }
        if (asked.breakdown)
        {
            const bool back = jam.resting();
            const auto spot = nextSpot (back ? 1 : 4);
            if (! back)
                jam.breakdown (spot.found ? spot.n : jam.bar, spot.step);
            else if (spot.found && spot.step <= 14)   // a roll to the end of the bar, and everything lands on the 1
            {
                jam.land (spot.n + 1);
                find (spot.n)->hand = spot.step;
            }
            else
                jam.land (spot.found ? spot.n + 2 : jam.bar + 1);
            change (back ? 1 : 4);
        }
        if (asked.roll)
        {
            // From the next step to the end of the bar. With less than two steps left, the next bar ends with one
            const auto spot = nextSpot (1);
            if (! spot.found || spot.step > 14)
                jam.handNext = 12;
            else if (auto* bar = find (spot.n); bar->hand < 0)
            {
                bar->hand = spot.step;
                change (1);
            }
        }
    }

    MadeBar* find (long n) noexcept
    {
        for (int i = 0; i < bars; ++i)
            if (made[index (i)].n == n)
                return &made[index (i)];
        return nullptr;
    }
    // Where a change can come in: the next step that is a multiple of grid, in the bars made so far
    Spot nextSpot (int grid) const noexcept
    {
        for (int i = 0; i < bars; ++i)
        {
            const auto n = made[index (i)].n;
            if (n < current)
                continue;
            const auto step = std::max (0, static_cast<int> (std::ceil ((settled - lineOf (n)) * 4.0 / grid - 0.01)) * grid);
            if (step < 16)
                return { n, step, true };
        }
        return {};
    }
    // What is playing is made up again from there on, and so is any bar after it
    void change (int grid) noexcept
    {
        const auto spot = nextSpot (grid);
        jam.arrive (spot.found ? spot.n : jam.bar);
        for (int i = 0; spot.found && i < bars; ++i)
        {
            auto& bar = made[index (i)];
            if (bar.n < spot.n)
                continue;
            const auto start = bar.n == spot.n ? spot.step : 0;
            old = bar;
            jam.make (fresh, old.n, old.hand);
            bar = fresh;
            bar.count = 0;
            for (int h = 0; h < old.count; ++h)
                if (auto hit = old.hits[index (h)]; hit.at < start - 0.5)
                {
                    if (hit.beat == fresh.beat)
                        hit.top = fresh.top[index (laneGroups[index (hit.lane)])];
                    bar.add (hit);
                }
            for (int h = 0; h < fresh.count; ++h)
                if (auto hit = fresh.hits[index (h)]; hit.at >= start - 0.5)
                {
                    if (old.beat != fresh.beat)   // none of another beat's hits can come before its kit
                        hit.at = std::max (hit.at, static_cast<double> (start));
                    bar.add (hit);
                }
        }
        dress (jam.state().beat, spot.found ? lineOf (spot.n) + spot.step / 4.0 : lineOf (jam.bar));
    }
    void dress (int beat, double at) noexcept
    {
        dressing = beat;
        dressAt = at;
    }

    void show (double at) noexcept
    {
        const auto& s = jam.state();
        shown = { s.beat, set != nullptr && isBeat (s.beat) ? set->beats[index (s.beat)].top : 0 };
        stepNow = -1;
        if (at < 0.0 && current < 0)
            return;
        if (const auto* bar = find (current); current >= 0 && bar != nullptr)
        {
            const auto step = static_cast<int> ((at - lineOf (current)) * 4.0 + 1.0e-4);
            shown = { bar->beat, std::max (0, bar->track), jam.over() && at >= lineOf (jam.bar), bar->left, jam.breakdownBars(), (bar->hand >= 0 && bar->left == 0) || jam.handNext >= 0 };
            stepNow = shown.over ? -1 : std::clamp (step, 0, 15);
        }
    }

    bool isOut (const Asked& asked, const Strike& hit) const noexcept
    {
        const auto lane = index (hit.lane);
        return (asked.out[index (laneGroups[lane])] && ! (hit.roll && hit.always)) || (! hit.roll && set->beats[index (hit.beat)].extra[lane] && asked.out[lane]);
    }

    int kitOf (int beat) const noexcept { return set->beats[index (beat)].kit - 1; }   // counted from 0, as it is sent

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
        const auto& levels = set->beats[index (levelsFor)].levels;
        for (std::size_t d = 0; d < levels.size(); ++d)
            if (levels[d] >= 0)
                add (atSample, 0xb0 | tr6s::channel, tr6s::drums[d].level, levels[d] + off > 127 ? levels[d] - off : levels[d] + off);
    }

    void strike (const Strike& hit, double accents, int atSample, double each) noexcept
    {
        const auto& beat = set->beats[index (hit.beat)];
        const auto dB = 40.0 * std::log10 (Jam::accented (hit.level, hit.top, accents * 2.0) / beatfile::top);
        for (const auto& part : beat.plays[index (hit.lane)])
        {
            auto& left = held[index (part.drum)];
            if (left > 0)
                release (part.drum, std::min (left - 1, atSample));
            add (atSample, 0x90 | tr6s::channel, tr6s::drums[index (part.drum)].note, beatfile::velocityFor (beat.loud[index (part.drum)], dB + part.under));
            left = atSample + 1 + static_cast<int> (std::min (shortNote * sampleRate, 0.1 / each));
        }
    }
    void release (int drum, int atSample) noexcept
    {
        add (atSample, 0x80 | tr6s::channel, tr6s::drums[index (drum)].note, 0);
        held[index (drum)] = 0;
    }
    void say (int number, int bar, int atSample) noexcept
    {
        const std::array<std::array<int, 3>, 2> notes { { { markBeat, number & 127, 1 }, { markBar, bar % 128, 1 + bar / 128 } } };
        for (std::size_t i = 0; i < marks.size(); ++i)
        {
            if (marks[i].left > 0)
                endMark (marks[i], std::min (marks[i].left - 1, atSample));
            add (atSample, 0x90 | notes[i][0], notes[i][1], std::min (notes[i][2], 127));
            marks[i] = { notes[i][0], notes[i][1], atSample + 1 + static_cast<int> (shortMark * sampleRate) };
        }
    }
    struct Mark
    {
        int channel = 0, note = 0, left = 0;   // samples until it is let go, from the block's start, plus one; 0 is not held
    };
    void endMark (Mark& m, int atSample) noexcept
    {
        add (atSample, 0x80 | m.channel, m.note, 0);
        m.left = 0;
    }
    void letGo() noexcept
    {
        for (auto& m : marks)
            if (m.left > 0)
                endMark (m, 0);
        for (std::size_t d = 0; d < held.size(); ++d)
            if (held[d] > 0)
                release (static_cast<int> (d), 0);
    }
    void add (int atSample, int status, int first, int second) noexcept
    {
        if (count < static_cast<int> (sent.size()))
            sent[index (count++)] = { atSample, { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (first), static_cast<std::uint8_t> (std::max (0, second)) }, second < 0 ? 2 : 3 };
    }

    const Set* set = nullptr;
    Jam jam;
    double sampleRate = 48000.0;
    double next = 0.0;                    // the beat the last block ended on
    double settled = 0.0;                 // a press changes what comes after this
    long zero = 0;                        // the host's bar that bar 0 is on
    std::array<MadeBar, 6> made {};       // the bars made up so far, from the one before the one being heard
    int bars = 0;
    long current = -1;                    // the bar being heard, or -1
    MadeBar fresh, old;
    int dressing = -1;                    // the beat whose kit is to be asked for, and when it is for
    double dressAt = 0.0;
    Place shown;
    int stepNow = -1, kit = -1, levelsFor = 0;
    std::array<int, 6> levelsIn {};
    long stopped = 0;
    int setups = 0;
    bool playing = false;
    std::array<Mark, 2> marks {};         // what is being said of the bar
    long said = none;                     // the last bar it was said of, and whose it was
    int saidBeat = -1;
    std::array<int, tr6s::drums.size()> held {};   // samples until each is let go, from the block's start, plus one; 0 is not held
    std::array<Message, 512> sent {};
    int count = 0;
};
}
