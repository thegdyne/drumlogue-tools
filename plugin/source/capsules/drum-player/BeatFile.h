#pragma once

#include "DrumlogueMap.h"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <string>
#include <juce_core/juce_core.h>
#include <vector>

// A set of beats, as the drumlogue tool's `set` plays it: the sound (a program, its knobs, the master volume) and the
// beats, ready to play. Read off the audio thread.
namespace capsule
{
// What is dropped out together, as in the tool: the low tom under the snare and the rimshot go with the snare.
enum Group { kick = 1, snare = 2, hats = 4 };

struct Hit
{
    double step = 0.0;   // sixteenths from its bar's line; early ones are below 0
    int part = 0, level = 0, group = 0;
    int grid = 0;        // its step, 0 to 15, wherever in it it falls
};

// Two bars of one group, as the track plays them.
struct Pattern
{
    std::array<int, 2> bars {};   // which of the beat's bars
    int count = 0, times = 0;     // hits in the two, and how often the track plays them
};

struct Beat
{
    int number = 0;
    double bpm = 0.0;                       // its own
    std::vector<std::vector<Hit>> bars;     // each in time order
    // What it offers (Patterns.h). Every one is a bar of the track.
    std::array<std::vector<Pattern>, 3> ladders;   // kick, snare, hats: from sparse to busy
    std::array<int, 3> usual {};                   // the place in each of what the track plays most
    std::vector<int> fills;                        // bars that break the pattern, from small to big
};

struct Set
{
    enum State { ready, noFile, unreadable, noBeat };
    struct Turn { int channel, cc, value; };
    static constexpr std::size_t most = 8;        // beats; a file's others are left out
    static constexpr std::size_t mostFills = 22;  // as many as the fill controls can name

    State state = noFile;
    int program = -1;
    std::vector<Turn> turns;    // the knobs, in the file's order, then the master volume
    std::vector<Beat> beats;    // in the order of their numbers
    struct Fill { int beat, bar; };
    std::vector<Fill> fills;    // every beat's, in order
    double earliest = 0.0;      // the step of the hit furthest ahead of its bar, 0 or below
};

}

#include "Patterns.h"

namespace capsule
{
namespace beatfile
{
inline int partNamed (const juce::String& name)
{
    for (std::size_t i = 0; i < drumlogue::parts.size(); ++i)
        if (name == drumlogue::parts[i].name)
            return static_cast<int> (i);
    return -1;
}

inline bool turn (Set& set, int part, const juce::String& knob, const juce::var& value)
{
    if (!(value.isInt() || value.isInt64() || value.isDouble()) || static_cast<int> (value) < 0 || static_cast<int> (value) > 127)
        return false;
    for (const auto& k : drumlogue::knobs)
        if (k.part == part && knob == k.name)
        {
            set.turns.push_back ({ drumlogue::parts[static_cast<std::size_t> (part)].channel, k.cc, static_cast<int> (value) });
            return true;
        }
    return false;
}

// A01 to H16, to 0 to 127, or -1. E01 is never loaded.
inline int programNamed (const juce::String& text)
{
    const auto bank = text.toUpperCase()[0] - 'A';
    const auto number = text.substring (1).getIntValue();
    const auto program = static_cast<int> (bank) * 16 + number - 1;
    return bank >= 0 && bank < 8 && number >= 1 && number <= 16 && program != 64 ? program : -1;
}

inline bool readBeat (Beat& beat, const juce::var& from)
{
    const auto count = static_cast<int> (from["bars"]);
    beat.bpm = static_cast<double> (from["bpm"]);
    const auto* lanes = from["clean"].getDynamicObject();
    if (count < 1 || count > 9999 || !(beat.bpm > 0.0) || lanes == nullptr)
        return false;
    beat.bars.resize (static_cast<std::size_t> (count));
    for (const auto& lane : lanes->getProperties())
    {
        const auto name = lane.name.toString();
        const auto* hits = lane.value.getArray();
        const auto known = std::any_of (drumlogue::lanes.begin(), drumlogue::lanes.end(), [&] (const auto& l) { return name == l.name; });
        if (hits == nullptr || !known)
            return false;
        const auto group = name == "kick" ? kick : name == "hat" || name == "open hat" ? hats : snare;
        for (const auto& hit : *hits)
        {
            if (!hit.isArray() || hit.size() != 3)
                return false;
            const auto at = static_cast<int> (hit[0]) - 1;
            if (at < 0 || at >= count * 16)
                continue;   // the tool never reaches these either
            const auto bar = static_cast<std::size_t> (at / 16);
            for (const auto& l : drumlogue::lanes)
                if (name == l.name)
                    beat.bars[bar].push_back ({ at % 16 + static_cast<double> (hit[1]), l.part, juce::jlimit (1, 127, static_cast<int> (hit[2])), group, at % 16 });
        }
    }
    for (auto& bar : beat.bars)
        std::stable_sort (bar.begin(), bar.end(), [] (const Hit& a, const Hit& b) { return a.step < b.step; });
    workOut (beat);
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
    const auto sound = file["sound"];
    set.program = programNamed (sound["kit"].toString());
    const auto* parts = sound["knobs"].getDynamicObject();
    const auto* beats = file["beats"].getDynamicObject();
    if (set.program < 0 || parts == nullptr || beats == nullptr)
        return set;
    for (const auto& part : parts->getProperties())
    {
        const auto index = partNamed (part.name.toString());
        const auto* knobs = part.value.getDynamicObject();
        if (index < 0 || knobs == nullptr)
            return set;
        for (const auto& knob : knobs->getProperties())
            if (!turn (set, index, knob.name.toString(), knob.value))
                return set;
    }
    if (sound.hasProperty ("master") && !turn (set, partNamed ("FX"), "master_volume", sound["master"]))
        return set;

    for (const auto& one : beats->getProperties())
    {
        Beat beat;
        beat.number = one.name.toString().getIntValue();
        if (beat.number < 1 || !readBeat (beat, one.value))
            return set;
        set.beats.push_back (std::move (beat));
    }
    std::sort (set.beats.begin(), set.beats.end(), [] (const Beat& a, const Beat& b) { return a.number < b.number; });
    if (set.beats.size() > Set::most)
        set.beats.resize (Set::most);
    for (std::size_t i = 0; i < set.beats.size(); ++i)
        for (const auto bar : set.beats[i].fills)
            if (set.fills.size() < Set::mostFills)
                set.fills.push_back ({ static_cast<int> (i), bar });
    for (const auto& beat : set.beats)
        for (const auto& bar : beat.bars)
            if (!bar.empty())
                set.earliest = std::min (set.earliest, bar.front().step);
    set.state = set.beats.empty() ? Set::noBeat : Set::ready;
    return set;
}

// Where the beats are: DRUM_PLAYER_BEATS if it is set (for the checks), or else
// ~/.config/Drum Player/beats.json on Linux and ~/Library/Drum Player/beats.json on a Mac.
inline Set open()
{
    const auto set = juce::SystemStats::getEnvironmentVariable ("DRUM_PLAYER_BEATS", {});
    const auto file = set.isNotEmpty() ? juce::File (set)
                                       : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Drum Player").getChildFile ("beats.json");
    return file.existsAsFile() ? read (file.loadFileAsString()) : Set {};
}
}
}
