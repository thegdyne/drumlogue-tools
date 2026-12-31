#pragma once

#include "DrumlogueMap.h"
#include <algorithm>
#include <juce_core/juce_core.h>
#include <vector>

// A set of beats, as the drumlogue tool's `set` plays it: the sound (a program, its knobs, the master volume) and one of
// its beats, ready to play. Read off the audio thread.
namespace capsule
{
struct Hit
{
    double step = 0.0;   // sixteenths from its bar's line; early ones are below 0
    int part = 0, level = 0;
};

struct Song
{
    enum State { ready, noFile, unreadable, noBeat };
    struct Turn { int channel, cc, value; };

    State state = noFile;
    int program = -1;
    std::vector<Turn> turns;                // the knobs, in the file's order, then the master volume
    double bpm = 0.0;                       // the beat's own
    std::vector<std::vector<Hit>> bars;     // each in time order
    int back = 0;                           // the first bar with kick, snare and hats: where it starts, and returns to

    // The bar of the beat that plays on this bar of the host's song.
    const std::vector<Hit>& barOn (long hostBar) const
    {
        const auto round = static_cast<long> (bars.size()) - back;
        return bars[static_cast<std::size_t> (back + ((hostBar % round) + round) % round)];
    }
};

namespace beatfile
{
inline int partNamed (const juce::String& name)
{
    for (std::size_t i = 0; i < drumlogue::parts.size(); ++i)
        if (name == drumlogue::parts[i].name)
            return static_cast<int> (i);
    return -1;
}

inline bool turn (Song& song, int part, const juce::String& knob, const juce::var& value)
{
    if (!(value.isInt() || value.isInt64() || value.isDouble()) || static_cast<int> (value) < 0 || static_cast<int> (value) > 127)
        return false;
    for (const auto& k : drumlogue::knobs)
        if (k.part == part && knob == k.name)
        {
            song.turns.push_back ({ drumlogue::parts[static_cast<std::size_t> (part)].channel, k.cc, static_cast<int> (value) });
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

// Anything it doesn't understand makes the whole file unreadable: better silent than wrong.
inline Song read (const juce::String& text, const juce::String& beatName)
{
    Song song;
    song.state = Song::unreadable;
    juce::var file;
    if (juce::JSON::parse (text, file).failed())
        return song;
    const auto sound = file["sound"];
    song.program = programNamed (sound["kit"].toString());
    const auto* parts = sound["knobs"].getDynamicObject();
    if (song.program < 0 || parts == nullptr)
        return song;
    for (const auto& part : parts->getProperties())
    {
        const auto index = partNamed (part.name.toString());
        const auto* knobs = part.value.getDynamicObject();
        if (index < 0 || knobs == nullptr)
            return song;
        for (const auto& knob : knobs->getProperties())
            if (!turn (song, index, knob.name.toString(), knob.value))
                return song;
    }
    if (sound.hasProperty ("master") && !turn (song, partNamed ("FX"), "master_volume", sound["master"]))
        return song;

    if (!file["beats"].hasProperty (juce::Identifier (beatName)))
    {
        song.state = Song::noBeat;
        return song;
    }
    const auto beat = file["beats"][juce::Identifier (beatName)];
    const auto count = static_cast<int> (beat["bars"]);
    song.bpm = static_cast<double> (beat["bpm"]);
    const auto* lanes = beat["clean"].getDynamicObject();
    if (count < 1 || count > 9999 || !(song.bpm > 0.0) || lanes == nullptr)
        return song;
    song.bars.resize (static_cast<std::size_t> (count));
    std::vector<int> full (static_cast<std::size_t> (count), 0);
    for (const auto& lane : lanes->getProperties())
    {
        const auto name = lane.name.toString();
        const auto* hits = lane.value.getArray();
        const auto known = std::any_of (drumlogue::lanes.begin(), drumlogue::lanes.end(), [&] (const auto& l) { return name == l.name; });
        if (hits == nullptr || !known)
            return song;
        const auto bit = name == "kick" ? 1 : name == "snare" ? 2 : name == "hat" ? 4 : 0;
        for (const auto& hit : *hits)
        {
            if (!hit.isArray() || hit.size() != 3)
                return song;
            const auto at = static_cast<int> (hit[0]) - 1;
            if (at < 0 || at >= count * 16)
                continue;   // the tool never reaches these either
            const auto bar = static_cast<std::size_t> (at / 16);
            full[bar] |= bit;
            for (const auto& l : drumlogue::lanes)
                if (name == l.name)
                    song.bars[bar].push_back ({ at % 16 + static_cast<double> (hit[1]), l.part, juce::jlimit (1, 127, static_cast<int> (hit[2])) });
        }
    }
    for (auto& bar : song.bars)
        std::stable_sort (bar.begin(), bar.end(), [] (const Hit& a, const Hit& b) { return a.step < b.step; });
    const auto first = std::find (full.begin(), full.end(), 7);
    song.back = first == full.end() ? 0 : static_cast<int> (first - full.begin());
    song.state = Song::ready;
    return song;
}

// Where the beats are: DRUM_PLAYER_BEATS if it is set (for the checks), or else
// ~/.config/Drum Player/beats.json on Linux and ~/Library/Drum Player/beats.json on a Mac.
inline Song open()
{
    const auto set = juce::SystemStats::getEnvironmentVariable ("DRUM_PLAYER_BEATS", {});
    const auto file = set.isNotEmpty() ? juce::File (set)
                                       : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Drum Player").getChildFile ("beats.json");
    return file.existsAsFile() ? read (file.loadFileAsString(), "9") : Song {};
}
}
}
