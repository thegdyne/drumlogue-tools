#pragma once

#include "BeatFile.h"

// What is played, bar by bar: the whole track, or a loop of it, with breakdowns, rolls and Energy. The page's own rules
// (sketch/, SeedPlayer), which tools/seed/parity.mjs holds it to. It knows bars, not time: that is Player's.
namespace capsule
{
struct RollSize
{
    std::array<double, 20> steps;   // one that comes by itself
    int count;
    int every, fast;                // one by hand: steps apart, and the step its speed doubles from
    double loud;
};
inline constexpr std::array<RollSize, 5> rolls { {
    { { 14, 15 }, 2, 2, 16, 0.7 },
    { { 12, 13, 14, 15 }, 4, 1, 16, 0.82 },
    { { 12, 13, 14, 14.5, 15, 15.5 }, 6, 1, 12, 0.92 },
    { { 8, 9, 10, 11, 12, 12.5, 13, 13.5, 14, 14.5, 15, 15.5 }, 12, 1, 8, 1.0 },
    { { 0, 2, 4, 6, 8, 9, 10, 11, 12, 12.5, 13, 13.5, 14, 14.5, 15, 15.5 }, 16, 1, 0, 1.0 },
} };

struct Strike
{
    double at = 0.0;   // in steps from its bar's line
    int lane = 0, level = 0;
    bool roll = false, done = false;
    bool always = false;               // a roll by hand, heard even with the snare out
    int beat = 0;                      // whose it is, and so what it strikes
    double top = 0.0;                  // its group's loudest hit in the bar
};
struct MadeBar
{
    long n = 0;
    int beat = 0;
    int track = -1;                    // the track's bar, or -1 in a loop
    int left = 0;                      // in a breakdown: bars to the drop, this one counted. Otherwise 0
    int hand = -1;                     // the step a roll by hand starts on
    bool byHand = false;
    std::array<double, 3> top {};      // each group's loudest hit
    std::array<Strike, 192> hits {};
    int count = 0;
    void add (const Strike& s) noexcept
    {
        if (count < static_cast<int> (hits.size()))
            hits[static_cast<std::size_t> (count++)] = s;
    }
};

class Jam
{
public:
    enum Kind { track, pair, usual };   // all of it, two bars of it, or what it plays most
    struct State
    {
        Kind kind = track;
        int beat = 0;
        int first = 0, second = 0, phase = 0;   // of a pair
    };
    // Set by Player
    double energy = 0.5;
    int roll = 2, rest = 16;
    long here = 0;        // the bar being heard
    long bar = 0;         // the next to be made up
    int handNext = -1;    // the next bar ends with a roll from this step

    void load (const Set* from) noexcept
    {
        set = from;
        now = {};
        start();
    }
    // Stopped: the beat it was in, from its top. After the last one, the set.
    void start() noexcept
    {
        if (ended)
            now = {};
        bar = here = 0;
        handNext = -1;
        down.on = comingOn = ended = false;
        left.fill (-1);
        cue = -1;
        origin = -topOf (now.beat);
    }

    const State& state() const noexcept { return now; }
    bool over() const noexcept { return ended; }
    bool isLoop() const noexcept { return now.kind != track; }
    bool resting() const noexcept { return down.on && here < down.end; }
    int breakdownBars() const noexcept { return resting() ? static_cast<int> (down.length) : 0; }
    bool isComing() const noexcept { return comingOn; }
    long comingAt() const noexcept { return comingBar; }

    // Makes the next bar, or says false: the set is over.
    bool take (MadeBar& out) noexcept
    {
        const auto hand = std::exchange (handNext, -1);
        arrive (bar);
        if (now.kind == track && ! comingOn && bar - origin == barsOf (now.beat))
        {
            if (now.beat + 1 >= static_cast<int> (set->beats.size()))
            {
                ended = true;
                return false;
            }
            comingOn = true;
            comingBar = bar;
        }
        make (out, bar++, hand);
        return true;
    }
    void make (MadeBar& out, long n, int hand) noexcept
    {
        if (comingOn && n >= comingBar)
        {
            const auto next = now.beat + 1;
            barOf (out, { track, next }, n, hand, comingBar - topOf (next));
        }
        else
            barOf (out, now, n, hand, origin);
    }
    void handOver() noexcept
    {
        comingOn = down.on = false;
        left[index (now.beat)] = -1;
        cue = -1;
        now = { track, now.beat + 1 };
        origin = comingBar - topOf (now.beat);
    }
    void arrive (long n) noexcept
    {
        if (cue >= 0)
            origin = n - std::exchange (cue, -1);
    }

    void choose (int beat) noexcept
    {
        const bool whole = now.kind == track;
        swap ({ whole ? track : usual, beat });
        left[index (beat)] = -1;
        if (whole)
            cue = topOf (beat);
    }
    void follow (bool whole) noexcept
    {
        if (whole == (now.kind == track))
            return;
        if (whole)
            return swap ({ track, now.beat });
        const auto all = barsOf (now.beat);
        const auto at = resting() ? (down.from < 0 ? down.target : down.from + turn (here)) : mod (here - origin, all);
        const auto first = at - at % 2;
        swap ({ pair, now.beat, first, (first + 1) % all, mod (at - here, 2) });
    }
    // From step k of bar n. What is left of that bar comes on top.
    void breakdown (long n, int k) noexcept
    {
        const auto& beat = beatOf (now.beat);
        down = {};
        down.beat = now.beat;
        down.start = n;
        down.first = k > 0 ? n + 1 : n;
        down.from = beat.quiet;
        down.size = beat.quiet < 0 ? 2 : beat.quietBars;
        if (beat.quiet < 0)   // what is playing, without its kick and snare
            for (int i = 0; i < 2; ++i)
                down.hats[index (i)] = sourceOf (now, hats, here + i, origin);
        if (now.kind == track)   // where the track goes on: the bar it was left at, or the next with everything in
        {
            const auto all = barsOf (now.beat), at = mod (here - origin, all);
            down.target = at;
            for (int i = 0; i < all; ++i)
            {
                const auto& groups = beat.bars[index ((at + i) % all)].groups;
                if (! groups[0].empty() && ! groups[1].empty() && ! groups[2].empty())
                {
                    down.target = (at + i) % all;
                    break;
                }
            }
        }
        down.length = rest;
        down.on = true;
        land (down.first + rest);
    }
    void land (long end) noexcept
    {
        comingOn = ended = false;
        down.end = end;
        if (now.kind == track)
            origin = end - down.target;
    }
    void relast (long soonest) noexcept
    {
        if (! resting())
            return;
        land (std::max (down.first + rest, soonest));
        down.length = down.end - down.first;
    }

    static double accented (double level, double top, double amount) noexcept { return std::clamp (std::floor (top - (top - level) * amount + 0.5), 8.0, 127.0); }

private:
    struct Down
    {
        bool on = false;
        long start = 0, first = 0, end = 0, length = 0;
        int beat = 0, from = -1, size = 2, target = 0;
        std::array<int, 2> hats { -1, -1 };
    };
    struct Row
    {
        std::array<Hit, 160> hits {};
        int count = 0;
        void add (const Hit& h) noexcept
        {
            if (count < static_cast<int> (hits.size()))
                hits[static_cast<std::size_t> (count++)] = h;
        }
    };

    static std::size_t index (long i) noexcept { return static_cast<std::size_t> (i); }
    static int mod (long a, long b) noexcept { return static_cast<int> (((a % b) + b) % b); }
    const Beat& beatOf (int beat) const noexcept { return set->beats[index (beat)]; }
    int barsOf (int beat) const noexcept { return static_cast<int> (beatOf (beat).bars.size()); }
    int topOf (int beat) const noexcept { return set != nullptr && ! set->beats.empty() ? beatOf (beat).top : 0; }
    int turn (long n) const noexcept { return mod (n - down.first, down.size); }

    void swap (const State& to) noexcept
    {
        comingOn = ended = false;
        if (now.kind == track)
            left[index (now.beat)] = cue >= 0 ? cue : resting() ? down.target : mod (here - origin, barsOf (now.beat));
        cue = -1;
        down.on = false;
        now = to;
        if (to.kind == track)
            cue = left[index (to.beat)] >= 0 ? left[index (to.beat)] : topOf (to.beat);
    }

    // The bar of the beat that a group plays from in bar n, or -1
    int sourceOf (const State& s, int group, long n, long from) const noexcept
    {
        if (s.kind == track)
            return mod (n - from, barsOf (s.beat));
        if (s.kind == pair)
            return (n + s.phase) % 2 == 0 ? s.first : s.second;
        return beatOf (s.beat).main[index (group)][index (n % 2)];
    }

    void barOf (MadeBar& out, const State& s, long n, int hand, long from) noexcept
    {
        const bool quiet = down.on && n >= down.start && n < down.end;
        out.n = n;
        out.beat = quiet ? down.beat : s.beat;
        out.track = ! quiet && s.kind == track ? mod (n - from, barsOf (s.beat)) : -1;
        out.left = quiet ? static_cast<int> (std::min (down.end - n, down.length)) : 0;
        out.hand = hand;
        out.count = 0;

        std::array<double, 32> steps {};
        int count = 0;
        if (quiet && n == down.end - 1)
        {
            count = rolls[index (roll)].count;
            std::copy_n (rolls[index (roll)].steps.begin(), count, steps.begin());
        }
        if (hand >= 0 && (count == 0 || hand <= steps[0]))
        {
            const auto& size = rolls[index (roll)];
            count = 0;
            for (int half = hand * 2; half < 32; ++half)
                if (half >= size.fast * 2 || (half - hand * 2) % (size.every * 2) == 0)
                    steps[index (count++)] = half * 0.5;
        }
        out.byHand = count > 0;
        const bool first = out.track >= 0 && out.track == topOf (s.beat);   // nothing of a beat comes before its first line, as its kit isn't on

        const auto& beat = beatOf (out.beat);
        for (int group = 0; group < 3; ++group)
        {
            const auto source = ! quiet ? sourceOf (s, group, n, from) : down.from >= 0 ? down.from + turn (n) : group == hats ? down.hats[index (turn (n))] : -1;
            Row row;
            if (source >= 0)
                energise (row, beat.bars[index (source)].groups[index (group)], group, beat);
            auto& top = out.top[index (group)];
            top = 0.0;
            for (int i = 0; i < row.count; ++i)
            {
                const auto& h = row.hits[index (i)];
                if (group == snare && count > 0 && h.step >= steps[0])
                    continue;
                out.add ({ first ? std::max (0.0, h.step + h.late) : h.step + h.late, h.lane, h.level });
                top = std::max (top, static_cast<double> (h.level));
            }
            if (group == snare)   // a roll climbs from the track's softest snare to its loudest, leaning on the beats
                for (int i = 0; i < count; ++i)
                {
                    const auto at = steps[index (i)];
                    const auto climb = (beat.snareLow + (beat.snareHigh - beat.snareLow) * (i + 1) / count) * (hand >= 0 ? rolls[index (roll)].loud : 1.0);
                    const auto level = std::floor ((std::fmod (at, 1.0) > 0.0 ? climb * 0.78 : std::fmod (at, 4.0) > 0.0 ? climb * 0.9 : climb) + 0.5);
                    out.add ({ at, laneSnare, static_cast<int> (level), true, false, true });
                    top = std::max (top, level);
                }
        }
        for (int i = 0; i < out.count; ++i)
        {
            auto& hit = out.hits[index (i)];
            hit.beat = out.beat;
            hit.top = out.top[index (laneGroups[index (hit.lane)])];
        }
    }

    // Below the middle the quietest, least important hits go, one by one. Above it, steps the track plays in its other bars come in.
    void energise (Row& out, const std::vector<Hit>& hits, int group, const Beat& beat) const noexcept
    {
        const auto size = static_cast<int> (std::min (hits.size(), out.hits.size()));
        if (energy < 0.5)
        {
            const auto weigh = [group] (const Hit& h) {
                return h.level + (group == snare ? (h.step % 8 == 4 && h.lane == laneSnare ? 200 : 0) : h.step == 0 ? 100 : h.step % 8 == 0 ? 30 : h.step % 4 == 0 ? 20 : h.step % 2 == 0 ? 8 : 0);
            };
            const auto can = std::max (0, size - (group == hats ? 2 : 1));
            for (int i = 0; i < size; ++i)
            {
                const auto& h = hits[index (i)];
                int before = 0;   // how many go sooner than this one
                for (int j = 0; j < size; ++j)
                {
                    const auto& o = hits[index (j)];
                    const auto a = weigh (o), b = weigh (h);
                    before += a < b || (a == b && (o.step > h.step || (o.step == h.step && j < i)));
                }
                if (before >= can || ! ((before + 0.5) / can < 1.0 - energy * 2.0))
                    out.add (h);
            }
            return;
        }
        std::array<bool, 16> used {};
        for (int i = 0; i < size; ++i)
        {
            out.add (hits[index (i)]);
            used[index (hits[index (i)].step)] = true;
        }
        static constexpr std::array most { 4, 3, 16 };   // that it adds to a bar
        std::array<const Hit*, 16> spare {};
        int count = 0;
        if (size > 0)
            for (const auto& h : beat.pool[index (group)])
                if (! used[index (h.step)] && count < most[index (group)])
                {
                    used[index (h.step)] = true;
                    spare[index (count++)] = &h;
                }
        for (int i = 0; i < count; ++i)
            if ((i + 0.5) / count < energy * 2.0 - 1.0)
                out.add (*spare[index (i)]);
    }

    const Set* set = nullptr;
    State now;
    long origin = 0;                       // the bar the track's first one falls on
    int cue = -1;                          // the track's bar to go on from, at the next change
    std::array<int, Set::most> left {};    // for each track, the bar it was left at
    Down down;
    bool comingOn = false, ended = false;
    long comingBar = 0;                    // where the set's next beat takes over
};
}
