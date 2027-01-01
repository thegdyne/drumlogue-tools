#pragma once

#include "Tr6s.h"
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>
#include <map>
#include <set>
#include <vector>

// The set: whole beats, in the order they are played. "set" in the file gives that, and each one's kit, as [[beat, kit], ...],
// and after the kit, if it isn't the first, the bar it starts from. Without it, they
// go in the file's order, on kits from 86 up. Read off the audio thread.
namespace capsule
{
enum Group { kick, snare, hats };
// Every drum a beat can have. The first three have a button of their own, and so has each of `extras` in a beat where it comes on top.
enum Lane { laneKick, laneSnare, laneHat, laneSnare2, laneRim, laneOpenHat, laneCount };
inline constexpr std::array<const char*, laneCount> laneNames { "kick", "snare", "hat", "snare 2", "rim", "open hat" };
inline constexpr std::array<int, laneCount> laneGroups { kick, snare, hats, snare, snare, hats };

// How loud a drum is at velocity 30, 80 and 127, in dB.
using Loud = std::array<double, 3>;

struct Hit
{
    int step = 0;        // 0 to 15
    double late = 0.0;   // in steps, or early, below 0
    int lane = 0, level = 0;
};
struct Bar
{
    std::array<std::vector<Hit>, 3> groups;   // each in time order
};
struct Play
{
    int drum = 0;
    double under = 0.0;   // dB
};

struct Beat
{
    int number = 0;
    int kit = 0;                                      // as the machine shows it, from 1
    int top = 0;                                      // the bar it starts from
    double bpm = 0.0;                                 // the record's own. The host's is the one played
    std::vector<Bar> bars;
    std::array<bool, laneCount> extra {};             // beside the group's first drum, so it has its own button
    std::array<int, tr6s::drums.size()> levels {};    // each drum's level knob, or -1 if the beat doesn't use it
    std::array<Loud, tr6s::drums.size()> loud {};
    std::array<std::vector<Play>, laneCount> plays;   // what each lane strikes

    // Found once, when the file is read, for jamming:
    std::array<std::vector<Hit>, 3> pool;             // every step it plays more than once, the commonest first. Energy adds from these
    std::array<std::array<int, 2>, 3> main {};        // the two bars it plays most, for each group, or -1
    double snareLow = 66.0, snareHigh = 110.0;        // its softest and loudest snare, which a roll goes between
    int quiet = -1, quietBars = 0;                    // where its quietest bars without a kick are: eight, or four, or none (-1)
};

struct Set
{
    enum State { ready, noFile, unreadable, noBeat };
    static constexpr std::size_t most = 8;
    State state = noFile;
    std::vector<Beat> beats;
};

namespace beatfile
{
// The velocity for a hit this many dB from a loud one.
inline constexpr double top = 118.0;
inline double loudness (const Loud& l, double v)
{
    return v < 30.0 ? l[0] + 40.0 * std::log10 (v / 30.0) : v <= 80.0 ? l[0] + (l[1] - l[0]) * (v - 30.0) / 50.0
                                                                      : l[1] + (l[2] - l[1]) * (v - 80.0) / 47.0;
}
inline int velocityFor (const Loud& l, double dB)
{
    const auto want = loudness (l, top) + dB;
    int low = 1, high = 127;
    while (low < high)
    {
        const int v = (low + high) / 2;
        if (loudness (l, v) < want)
            low = v + 1;
        else
            high = v;
    }
    return low;
}

inline bool isNumber (const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

inline int drumNamed (const juce::String& name)
{
    for (std::size_t i = 0; i < tr6s::drums.size(); ++i)
        if (name == tr6s::drums[i].name)
            return static_cast<int> (i);
    return -1;
}

// The beat's own sounds are in `tr6s`. `closest` holds, for some drums, one nearer the record, on the same parts: always used, as the
// saved kits have those.
struct Sound
{
    std::array<Loud, tr6s::drums.size()> loud {};
    std::array<int, tr6s::drums.size()> levels {};
};
inline bool take (Sound& sound, const juce::var& from)
{
    if (const auto* levels = from["levels"].getDynamicObject())
        for (const auto& one : levels->getProperties())
        {
            const auto d = drumNamed (one.name.toString());
            if (d < 0 || ! isNumber (one.value) || static_cast<int> (one.value) < 0 || static_cast<int> (one.value) > 127)
                return false;
            sound.levels[static_cast<std::size_t> (d)] = one.value;
        }
    if (const auto* loud = from["loud"].getDynamicObject())
        for (const auto& one : loud->getProperties())
        {
            const auto d = drumNamed (one.name.toString());
            if (d < 0 || one.value.size() != 3)
                return false;
            for (int i = 0; i < 3; ++i)
                sound.loud[static_cast<std::size_t> (d)][static_cast<std::size_t> (i)] = one.value[i];
        }
    return true;
}

// ---- What a beat is made of. These are the page's own rules (sketch/, readBeat, readPool and quietest)
using Steps = std::vector<int>;
inline Steps stepsOf (const std::vector<Hit>& hits)
{
    Steps steps;
    for (const auto& h : hits)
        steps.push_back (h.lane * 16 + h.step);
    return steps;
}
inline int apart (const Bar& a, const Bar& b)
{
    std::set<int> x, y;
    for (std::size_t g = 0; g < 3; ++g)
    {
        for (const auto s : stepsOf (a.groups[g])) x.insert (s);
        for (const auto s : stepsOf (b.groups[g])) y.insert (s);
    }
    return static_cast<int> (std::count_if (x.begin(), x.end(), [&] (int s) { return ! y.contains (s); }) + std::count_if (y.begin(), y.end(), [&] (int s) { return ! x.contains (s); }));
}

// Fills: bars unlike the ones two before and two after them, in a track that then goes on as it was.
inline std::set<int> fillsOf (const Beat& beat, int back)
{
    const auto& bars = beat.bars;
    const auto total = static_cast<int> (bars.size());
    const auto bar = [&] (int b) -> const Bar& { return bars[static_cast<std::size_t> (b)]; };
    const auto whole = [&] (int b) { return std::array { stepsOf (bar (b).groups[0]), stepsOf (bar (b).groups[1]), stepsOf (bar (b).groups[2]) }; };
    const auto playing = [&] (int b) { return std::array { bar (b).groups[0].empty(), bar (b).groups[1].empty(), bar (b).groups[2].empty() }; };
    std::map<std::array<Steps, 3>, int> often;
    for (int b = 0; b < total; ++b)
        ++often[whole (b)];
    std::array<int, 8> starts {};
    for (int b = 1; b < total; ++b)
        if (playing (b) != playing (b - 1))
            ++starts[static_cast<std::size_t> (b % 8)];
    const auto most = std::max_element (starts.begin(), starts.end());
    const auto phrase = *most > 0 ? static_cast<int> (most - starts.begin()) : back % 8;
    std::set<int> fills;
    for (int b = 2; b < total; ++b)
    {
        const auto far = apart (bar (b), bar (b - 2));
        const bool onLine = (b - phrase + 8) % 8 == 7;
        const bool goesOn = b + 2 < total && apart (bar (b - 2), bar (b + 2)) < far;
        const auto empty = playing (b);
        if (far >= 3 && often[whole (b)] <= std::max (2.0, total / 16.0) && ! (empty[0] && empty[1] && empty[2]) && (goesOn || onLine))
            fills.insert (b);
    }
    return fills;
}

struct Pair
{
    int first = 0, second = 0, count = 0, times = 0;
};
// A group's two-bar patterns, sparse to busy, six at most.
inline std::vector<Pair> patternsOf (const Beat& beat, std::size_t group, int back, const std::set<int>& fills)
{
    const auto total = static_cast<int> (beat.bars.size());
    const auto hits = [&] (int b) -> const std::vector<Hit>& { return beat.bars[static_cast<std::size_t> (b)].groups[group]; };
    std::vector<Pair> all;
    std::map<std::pair<Steps, Steps>, std::size_t> found;
    for (int b = back % 2; b + 1 < total; b += 2)
    {
        if (fills.contains (b) || fills.contains (b + 1) || (hits (b).empty() && hits (b + 1).empty()))
            continue;
        const auto [at, fresh] = found.try_emplace ({ stepsOf (hits (b)), stepsOf (hits (b + 1)) }, all.size());
        if (fresh)
            all.push_back ({ b, b + 1, static_cast<int> (hits (b).size() + hits (b + 1).size()), 0 });
        ++all[at->second].times;
    }
    if (all.empty())
        for (int b = 0; b < total; ++b)
            if (! hits (b).empty())
            {
                all.push_back ({ b, b, 2 * static_cast<int> (hits (b).size()), 1 });
                break;
            }
    // One heard once is more likely a slip, and one with an empty bar a drum on its way in or out, unless it is what is played most.
    int common = -1;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].times > 1 && (common < 0 || all[i].times > all[static_cast<std::size_t> (common)].times))
            common = static_cast<int> (i);
    std::vector<Pair> steady;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].times > 1 && (static_cast<int> (i) == common || (! hits (all[i].first).empty() && ! hits (all[i].second).empty())))
            steady.push_back (all[i]);
    auto ladder = steady.empty() ? all : steady;
    std::stable_sort (ladder.begin(), ladder.end(), [] (const Pair& a, const Pair& b) { return a.count != b.count ? a.count < b.count : a.times > b.times; });
    if (ladder.size() > 6)
    {
        auto byTimes = ladder;
        std::stable_sort (byTimes.begin(), byTimes.end(), [] (const Pair& a, const Pair& b) { return a.times > b.times; });
        byTimes.resize (6);
        std::erase_if (ladder, [&] (const Pair& p) { return std::none_of (byTimes.begin(), byTimes.end(), [&] (const Pair& k) { return k.first == p.first; }); });
    }
    return ladder;
}

inline void study (Beat& beat)
{
    const auto total = static_cast<int> (beat.bars.size());
    int back = 0;
    for (int b = total - 1; b >= 0; --b)
    {
        const auto& groups = beat.bars[static_cast<std::size_t> (b)].groups;
        if (! groups[0].empty() && ! groups[1].empty() && ! groups[2].empty())
            back = b;
    }
    const auto fills = fillsOf (beat, back);
    for (std::size_t g = 0; g < 3; ++g)
    {
        const auto ladder = patternsOf (beat, g, back, fills);
        beat.main[g] = { -1, -1 };
        int times = 0;
        for (const auto& p : ladder)
            if (p.times > times)
            {
                times = p.times;
                beat.main[g] = { p.first, p.second };
            }
        if (g == snare)
        {
            double low = 1000.0, high = 0.0;
            for (const auto& p : ladder)
                for (const auto b : { p.first, p.second })
                    for (const auto& h : beat.bars[static_cast<std::size_t> (b)].groups[g])
                        if (h.lane == laneSnare)
                        {
                            low = std::min (low, static_cast<double> (h.level));
                            high = std::max (high, static_cast<double> (h.level));
                        }
            beat.snareHigh = high > 0.0 ? high : 110.0;
            beat.snareLow = std::min (low, beat.snareHigh * 0.6);
        }

        // Every step, by lane and then by when it was first played
        struct Seen
        {
            Hit hit;
            std::vector<int> levels;
        };
        std::vector<Seen> seen;
        for (int lane = 0; lane < laneCount; ++lane)
            for (const auto& bar : beat.bars)
                for (const auto& h : bar.groups[g])
                    if (h.lane == lane)
                    {
                        auto at = std::find_if (seen.begin(), seen.end(), [&] (const Seen& s) { return s.hit.lane == h.lane && s.hit.step == h.step; });
                        if (at == seen.end())
                            at = seen.insert (seen.end(), { h, {} });
                        at->levels.push_back (h.level);
                    }
        std::erase_if (seen, [] (const Seen& s) { return s.levels.size() < 2; });
        for (auto& s : seen)
        {
            std::sort (s.levels.begin(), s.levels.end());
            s.hit.level = s.levels[s.levels.size() / 2];
        }
        std::stable_sort (seen.begin(), seen.end(), [] (const Seen& a, const Seen& b) {
            return a.levels.size() != b.levels.size() ? a.levels.size() > b.levels.size() : a.hit.level != b.hit.level ? a.hit.level > b.hit.level : a.hit.step < b.hit.step;
        });
        for (const auto& s : seen)
            beat.pool[g].push_back (s.hit);
    }

    for (const int size : { 8, 4 })
    {
        std::size_t fewest = 0;
        for (int from = 0; from + size <= total; ++from)
        {
            std::size_t count = 0;
            bool fits = true;
            for (int b = from; b < from + size; ++b)
            {
                const auto& groups = beat.bars[static_cast<std::size_t> (b)].groups;
                const auto here = groups[1].size() + groups[2].size();
                fits = fits && groups[0].empty() && here > 0;
                count += here;
            }
            if (fits && (beat.quietBars == 0 || count < fewest))
            {
                fewest = count;
                beat.quiet = from;
                beat.quietBars = size;
            }
        }
        if (beat.quietBars != 0)
            break;
    }
}

inline bool readBeat (Beat& beat, const juce::var& from)
{
    const auto count = static_cast<int> (from["bars"]);
    beat.bpm = static_cast<double> (from["bpm"]);
    const auto* lanes = from["clean"].getDynamicObject();
    const auto machine = from["tr6s"];
    if (count < 1 || count > 9999 || ! (beat.bpm > 0.0) || lanes == nullptr || ! machine.isObject())
        return false;
    Sound sound;
    sound.loud.fill ({ -40.0, -32.0, -28.0 });
    sound.levels.fill (-1);
    if (! take (sound, machine))
        return false;
    if (const auto* closest = machine["closest"].getDynamicObject())
        for (const auto& one : closest->getProperties())
            if (! take (sound, one.value))
                return false;
    beat.levels = sound.levels;
    beat.loud = sound.loud;

    beat.bars.resize (static_cast<std::size_t> (count));
    std::array<bool, 3> begun {};
    // In this order, so that a group's first drum is the one its own button is for.
    static constexpr std::array order { laneKick, laneSnare, laneSnare2, laneRim, laneHat, laneOpenHat };
    for (const auto& lane : lanes->getProperties())
        if (std::none_of (laneNames.begin(), laneNames.end(), [&] (const char* n) { return lane.name.toString() == n; }))
            return false;
    for (const auto lane : order)
    {
        const auto l = static_cast<std::size_t> (lane);
        const auto hits = from["clean"][juce::Identifier (laneNames[l])];
        if (hits.size() == 0)
            continue;
        const auto group = static_cast<std::size_t> (laneGroups[l]);
        beat.extra[l] = std::exchange (begun[group], true);
        const auto plays = machine["plays"][juce::Identifier (laneNames[l])];
        if (plays.size() == 0)
            return false;
        for (const auto& play : *plays.getArray())
        {
            const auto d = drumNamed (play[0].toString());
            if (d < 0)
                return false;
            beat.plays[l].push_back ({ d, static_cast<double> (play[1]) });
        }
        for (const auto& hit : *hits.getArray())
        {
            if (hit.size() < 3)
                return false;
            const auto at = static_cast<int> (hit[0]) - 1;
            if (at >= 0 && at < count * 16)
                beat.bars[static_cast<std::size_t> (at / 16)].groups[group].push_back ({ at % 16, static_cast<double> (hit[1]), lane, static_cast<int> (hit[2]) });
        }
    }
    for (auto& bar : beat.bars)
        for (auto& hits : bar.groups)
            std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.step + a.late < b.step + b.late; });
    study (beat);
    return true;
}

// Anything it doesn't understand makes the whole file unreadable: better silent than wrong.
inline Set read (const juce::String& text)
{
    Set set;
    set.state = Set::unreadable;
    juce::var file;
    if (juce::JSON::parse (text, file).failed())
        return set;
    const auto* beats = file["beats"].getDynamicObject();
    if (beats == nullptr)
        return set;
    std::vector<std::array<int, 3>> order;   // beat, kit, first bar
    if (const auto* asked = file["set"].getArray())
        for (const auto& one : *asked)
            order.push_back ({ static_cast<int> (one[0]), static_cast<int> (one[1]), one.size() > 2 ? static_cast<int> (one[2]) : 1 });
    else
        for (const auto& one : beats->getProperties())
            order.push_back ({ one.name.toString().getIntValue(), tr6s::firstKit + static_cast<int> (order.size()), 1 });
    if (order.size() > Set::most)
        order.resize (Set::most);
    for (const auto& [number, kit, first] : order)
    {
        Beat beat;
        beat.number = number;
        beat.kit = kit;
        beat.top = first - 1;
        if (number < 1 || kit < 1 || kit > 128 || ! readBeat (beat, file["beats"][juce::Identifier (juce::String (number))]) || first < 1 || first > static_cast<int> (beat.bars.size()))
        {
            set.beats.clear();
            return set;
        }
        set.beats.push_back (std::move (beat));
    }
    set.state = set.beats.empty() ? Set::noBeat : Set::ready;
    return set;
}

// SEED_PLAYER_BEATS if it is set (for the checks), or else ~/.config/Seed Player/beats.json on Linux and
// ~/Library/Seed Player/beats.json on a Mac.
inline Set open()
{
    const auto named = juce::SystemStats::getEnvironmentVariable ("SEED_PLAYER_BEATS", {});
    const auto file = named.isNotEmpty() ? juce::File (named)
                                         : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Seed Player").getChildFile ("beats.json");
    return file.existsAsFile() ? read (file.loadFileAsString()) : Set {};
}
}
}
