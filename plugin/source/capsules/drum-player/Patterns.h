#pragma once

// Included by BeatFile.h. What a whole track offers to play with: its patterns from sparse to busy, and its fills. It only
// finds what is there: every pattern and fill is bars of the track. The same as sketch/engine.js, which tools/drums/parity.mjs checks.
namespace capsule
{
// Which group's row: kick 0, snare 1, hats 2.
constexpr int rowOf (int group) { return group == kick ? 0 : group == snare ? 1 : 2; }

inline void workOut (Beat& beat)
{
    const auto total = static_cast<int> (beat.bars.size());
    const auto at = [] (int i) { return static_cast<std::size_t> (i); };

    // Each bar's rows as text, to tell bars apart by: which drums, on which steps.
    std::vector<std::array<std::string, 3>> names (at (total));
    std::vector<std::array<int, 3>> counts (at (total));
    std::vector<std::set<int>> steps (at (total));
    for (int b = 0; b < total; ++b)
        for (const auto& hit : beat.bars[at (b)])
        {
            const auto row = at (rowOf (hit.group));
            const auto place = hit.part * 16 + hit.grid;
            names[at (b)][row] += std::to_string (place) + " ";
            ++counts[at (b)][row];
            steps[at (b)].insert (place);
        }
    const auto playing = [&] (int b) { return std::array { counts[at (b)][0] > 0, counts[at (b)][1] > 0, counts[at (b)][2] > 0 }; };
    int back = 0;
    while (back < total && playing (back) != std::array { true, true, true })
        ++back;
    if (back == total)
        back = 0;

    // Fills: a bar unlike the ones two before and two after it, in a track that then goes on as it was.
    const auto apart = [&] (int a, int b) {
        int n = 0;
        for (const auto place : steps[at (a)])
            n += steps[at (b)].count (place) == 0 ? 1 : 0;
        for (const auto place : steps[at (b)])
            n += steps[at (a)].count (place) == 0 ? 1 : 0;
        return n;
    };
    std::map<std::array<std::string, 3>, int> often;
    for (const auto& name : names)
        ++often[name];
    // Which bar of eight its sections start on: where drums most often come in or leave.
    std::array<int, 8> starts {};
    for (int b = 1; b < total; ++b)
        if (playing (b) != playing (b - 1))
            ++starts[at (b % 8)];
    const auto top = std::max_element (starts.begin(), starts.end());
    const auto phrase = *top > 0 ? static_cast<int> (top - starts.begin()) : back % 8;
    struct Found { int bar, far; bool onLine; };
    std::vector<Found> found;
    std::vector<bool> isFill (at (total), false);
    std::set<std::array<std::string, 3>> seen;
    for (int b = 2; b < total; ++b)
    {
        const auto far = apart (b, b - 2);
        const auto onLine = (b - phrase + 8) % 8 == 7;
        const auto goesOn = b + 2 < total && apart (b - 2, b + 2) < far;
        if (far < 3 || often[names[at (b)]] > std::max (2.0, total / 16.0) || steps[at (b)].empty() || !(goesOn || onLine))
            continue;
        isFill[at (b)] = true;
        if (seen.insert (names[at (b)]).second)
            found.push_back ({ b, far, onLine });
    }
    std::stable_sort (found.begin(), found.end(), [] (const Found& a, const Found& b) { return a.onLine != b.onLine ? a.onLine : a.far > b.far; });
    if (found.size() > 4)
        found.resize (4);
    std::stable_sort (found.begin(), found.end(), [] (const Found& a, const Found& b) { return a.far < b.far; });
    for (const auto& f : found)
        beat.fills.push_back (f.bar);

    for (std::size_t row = 0; row < 3; ++row)
    {
        std::vector<Pattern> all;
        std::map<std::pair<std::string, std::string>, std::size_t> known;
        for (int b = back % 2; b + 1 < total; b += 2)
        {
            if (isFill[at (b)] || isFill[at (b + 1)] || counts[at (b)][row] + counts[at (b + 1)][row] == 0)
                continue;
            const auto [place, fresh] = known.try_emplace ({ names[at (b)][row], names[at (b + 1)][row] }, all.size());
            if (fresh)
                all.push_back ({ { b, b + 1 }, counts[at (b)][row] + counts[at (b + 1)][row], 0 });
            ++all[place->second].times;
        }
        if (all.empty())   // a track of one bar, or one with this drum in a single odd bar
            for (int b = 0; b < total && all.empty(); ++b)
                if (counts[at (b)][row] > 0)
                    all.push_back ({ { b, b }, 2 * counts[at (b)][row], 1 });
        // One that comes round again is a pattern. One heard once is more likely a fill or a slip.
        auto& ladder = beat.ladders[row];
        // Two bars with nothing in one of them is mostly a drum on its way in or out, and sounds like a fault going round. It is
        // kept only if it is what the track plays most.
        int common = 1;
        for (const auto& p : all)
            common = std::max (common, p.times);
        const auto first = std::find_if (all.begin(), all.end(), [&] (const Pattern& p) { return p.times == common; });
        for (auto p = all.begin(); p != all.end(); ++p)
            if (p->times > 1 && (p == first || (counts[at (p->bars[0])][row] > 0 && counts[at (p->bars[1])][row] > 0)))
                ladder.push_back (*p);
        if (ladder.empty())
            ladder = all;
        std::stable_sort (ladder.begin(), ladder.end(), [] (const Pattern& a, const Pattern& b) { return a.count != b.count ? a.count < b.count : a.times > b.times; });
        if (ladder.size() > 6)   // the commonest six, still sparse to busy
        {
            std::vector<std::size_t> order (ladder.size());
            for (std::size_t i = 0; i < order.size(); ++i)
                order[i] = i;
            std::stable_sort (order.begin(), order.end(), [&] (std::size_t a, std::size_t b) { return ladder[a].times > ladder[b].times; });
            order.resize (6);
            std::sort (order.begin(), order.end());
            std::vector<Pattern> kept;
            for (const auto i : order)
                kept.push_back (ladder[i]);
            ladder = kept;
        }
        const auto most = std::max_element (ladder.begin(), ladder.end(), [] (const Pattern& a, const Pattern& b) { return a.times < b.times; });
        beat.usual[row] = most == ladder.end() ? 0 : static_cast<int> (most - ladder.begin());
    }
}
}
