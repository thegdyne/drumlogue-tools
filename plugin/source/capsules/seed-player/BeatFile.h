#pragma once

#include "Tr6s.h"
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>
#include <vector>

// The set: whole beats, in the order they are played. "set" in the file gives that, and each one's kit, as [[beat, kit], ...]. Without it, they
// go in the file's order, on kits from 86 up. Read off the audio thread.
namespace capsule
{
enum Group { kick, snare, hats };
// Every drum a beat can have. The first three have a button of their own, and so has each of `extras` in a beat where it comes on top.
enum Lane { laneKick, laneSnare, laneHat, laneSnare2, laneRim, laneOpenHat, laneCount };
inline constexpr std::array<const char*, laneCount> laneNames { "kick", "snare", "hat", "snare 2", "rim", "open hat" };
inline constexpr std::array<int, laneCount> laneGroups { kick, snare, hats, snare, snare, hats };

struct Hit
{
    double step = 0.0;   // sixteenths from its bar's line; early ones are below 0
    int lane = 0, drum = 0, velocity = 0;
};

struct Beat
{
    int number = 0;
    int kit = 0;                                      // as the machine shows it, from 1
    double bpm = 0.0;                                 // the record's own. The host's is the one played
    std::vector<std::vector<Hit>> bars;               // each in time order
    std::array<bool, laneCount> extra {};             // beside the group's first drum, so it has its own button
    std::array<int, tr6s::drums.size()> levels {};    // each drum's level knob, or -1 if the beat doesn't use it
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
// How loud a drum is at velocity 30, 80 and 127, in dB, and from that the velocity for a hit this many dB from a loud one.
using Loud = std::array<double, 3>;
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
        for (const auto& hit : *hits.getArray())
        {
            if (hit.size() < 3)
                return false;
            const auto at = static_cast<int> (hit[0]) - 1;
            if (at < 0 || at >= count * 16)
                continue;
            for (const auto& play : *plays.getArray())
            {
                const auto d = drumNamed (play[0].toString());
                if (d < 0)
                    return false;
                const auto dB = 40.0 * std::log10 (std::clamp (static_cast<double> (hit[2]), 8.0, 127.0) / top) + static_cast<double> (play[1]);
                beat.bars[static_cast<std::size_t> (at / 16)].push_back ({ at % 16 + static_cast<double> (hit[1]), lane, d, velocityFor (sound.loud[static_cast<std::size_t> (d)], dB) });
            }
        }
    }
    for (auto& bar : beat.bars)
        std::stable_sort (bar.begin(), bar.end(), [] (const Hit& a, const Hit& b) { return a.step < b.step; });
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
    std::vector<std::pair<int, int>> order;   // beat, kit
    if (const auto* asked = file["set"].getArray())
        for (const auto& one : *asked)
            order.emplace_back (static_cast<int> (one[0]), static_cast<int> (one[1]));
    else
        for (const auto& one : beats->getProperties())
            order.emplace_back (one.name.toString().getIntValue(), tr6s::firstKit + static_cast<int> (order.size()));
    if (order.size() > Set::most)
        order.resize (Set::most);
    for (const auto& [number, kit] : order)
    {
        Beat beat;
        beat.number = number;
        beat.kit = kit;
        if (number < 1 || kit < 1 || kit > 128 || ! readBeat (beat, file["beats"][juce::Identifier (juce::String (number))]))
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
