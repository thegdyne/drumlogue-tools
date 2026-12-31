#include "Rendition.h"
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

// The beat file and the player. The beat here is made up. How a real set compares with the drumlogue tool, hit for hit, is
// tools/drums/check.py, which runs [.drums-file] below.
namespace
{
// Three bars. The first has no snare, so it starts at the second. Its first kick is early for its bar.
const char* const madeUp = R"({
  "sound": { "kit": "D13", "knobs": { "BD": { "tune": 40, "decay": 50 }, "CH": { "level": 90 } }, "master": 100 },
  "beats": { "9": { "bpm": 120, "bars": 3, "clean": {
    "kick": [[1, 0.0, 110], [17, -0.25, 111], [25, 0.0, 112], [33, 0.0, 113]],
    "snare": [[21, 0.1, 100], [37, 0.0, 101]],
    "hat": [[1, 0.0, 60], [19, 0.0, 61], [48, 0.5, 62]],
    "rim": [[23, 0.0, 70]] } } } })";

constexpr long bar = 96000;   // samples, at 120
}

TEST_CASE ("Beat file: the sound and the beat are read", "[drums]")
{
    const auto set = capsule::beatfile::read (madeUp);
    REQUIRE (set.state == capsule::Set::ready);
    CHECK (set.program == 60);
    REQUIRE (set.turns.size() == 4);
    CHECK (set.turns[0].cc == 20);
    CHECK (set.turns[2].channel == 4);
    CHECK (set.turns[3].channel == 11);
    CHECK (set.turns[3].cc == 7);
    REQUIRE (set.beats.size() == 1);
    CHECK (set.beats[0].number == 9);
    CHECK (set.beats[0].bars.size() == 3);
    CHECK (set.beats[0].back == 1);
}

TEST_CASE ("Beat file: what it doesn't understand is not played, and E01 is never loaded", "[drums]")
{
    using capsule::Set;
    const juce::String text (madeUp);
    const auto state = [] (const juce::String& t) { return capsule::beatfile::read (t).state; };
    CHECK (state ("{ nonsense") == Set::unreadable);
    CHECK (state (text.replace ("D13", "E01")) == Set::unreadable);
    CHECK (state (text.replace ("D13", "J13")) == Set::unreadable);
    CHECK (state (text.replace ("\"tune\"", "\"tuna\"")) == Set::unreadable);
    CHECK (state (text.replace ("\"rim\"", "\"cowbell\"")) == Set::unreadable);
    CHECK (state (text.replace ("\"9\"", "\"nine\"")) == Set::unreadable);
    CHECK (state (R"({ "sound": { "kit": "D13", "knobs": {} }, "beats": {} })") == Set::noBeat);
}

TEST_CASE ("Player: the setup goes out while stopped, the program first, and never while it plays", "[drums]")
{
    Rendition r (capsule::beatfile::read (madeUp));
    r.run (6 * 48000, false);
    REQUIRE (r.of (0xc0).size() == 2);   // a second after loading, and once more
    const auto program = std::find_if (r.sent.begin(), r.sent.end(), [] (const auto& s) { return s.status == 0xc0; });
    REQUIRE (program + 4 < r.sent.end());
    CHECK (program->first == 60);
    CHECK ((program + 1)->first == 20);
    CHECK ((program + 1)->second == 40);
    CHECK ((program + 4)->status == 0xbb);
    CHECK ((program + 4)->second == 100);
    CHECK (r.of (0x90).empty());

    r.sent.clear();
    r.run (4 * bar, true);
    CHECK (r.of (0xc0).empty());
    CHECK (r.of (0xb0).empty());
    CHECK (! r.of (0x90).empty());
    r.sent.clear();
    r.run (5 * 48000, false);
    CHECK (r.of (0xc0).size() == 1);
    CHECK (r.inside);
}

TEST_CASE ("Player: every hit once, on its sample, whatever the block, and round again", "[drums]")
{
    for (const auto block : { 1, 64, 128, 441, 1024 })
    {
        Rendition r (capsule::beatfile::read (madeUp));
        r.block = block;
        r.run (6 * 48000, false);
        const auto start = r.now;
        r.run (4 * bar - 3000, true);   // the bars 2, 3, 2, 3, up to just before the next early kick
        const auto hits = r.of (0x90);
        // Sixteenths: 6000 samples. The first early kick is on the start, and the next is early for its own bar.
        const std::vector<std::pair<double, int>> expected {
            { 0, 111 }, { 2, 61 }, { 4.1, 100 }, { 6, 70 }, { 8, 112 }, { 16, 113 }, { 20, 101 }, { 31.5, 62 }, { 31.75, 111 },
            { 34, 61 }, { 36.1, 100 }, { 38, 70 }, { 40, 112 }, { 48, 113 }, { 52, 101 } };
        REQUIRE (hits.size() == expected.size());
        for (std::size_t i = 0; i < hits.size(); ++i)
        {
            CHECK (std::abs (static_cast<double> (hits[i].at - start) - expected[i].first * 6000.0) <= 1.0);
            CHECK (hits[i].second == expected[i].second);
        }
        CHECK (r.inside);
    }
}

TEST_CASE ("Player: moved into the middle of a bar, it waits for the next one; every note is let go", "[drums]")
{
    Rendition r (capsule::beatfile::read (madeUp));
    r.run (6 * 48000, false);
    r.run (bar, true);
    r.sent.clear();
    r.beat = 9.0;   // a beat into bar 3
    const auto start = r.now;
    r.run (2 * bar, true);
    const auto hits = r.of (0x90);
    REQUIRE (! hits.empty());
    CHECK (hits.front().at - start == 3 * 24000);   // bar 4 of the song is bar 3 of the beat: its kick is on the line
    CHECK (hits.front().second == 113);
    r.sent.clear();
    r.run (1, false);
    r.beat = 0.0;
    r.run (3 * bar, true);
    r.run (4800, false);
    CHECK (r.of (0x90).size() == r.of (0x80).size());
}

namespace
{
// Two beats of two bars, in the wrong order in the file. In 11 each bar has its own kick, and the second bar is the full one.
const char* const two = R"({ "sound": { "kit": "D13", "knobs": {} }, "beats": {
  "11": { "bpm": 140, "bars": 2, "clean": { "kick": [[1, 0.0, 21], [17, 0.0, 22]], "snare": [[21, 0.0, 23]], "hat": [[19, 0.0, 24]] } },
  "2": { "bpm": 120, "bars": 2, "clean": { "kick": [[1, 0.0, 11], [17, 0.0, 12]], "snare": [[5, 0.0, 13]], "layer": [[5, 0.0, 14]],
         "rim": [[7, 0.0, 15]], "hat": [[3, 0.0, 16]], "open hat": [[15, 0.0, 17]] } } } })";

std::vector<int> levels (const Rendition& r)
{
    std::vector<int> found;
    for (const auto& s : r.of (0x90))
        found.push_back (s.second);
    return found;
}
}

TEST_CASE ("Player: a beat switched to comes in on the next bar, at its first full bar", "[drums]")
{
    Rendition r (capsule::beatfile::read (two));
    REQUIRE (r.set.beats.size() == 2);
    CHECK (r.set.beats[0].number == 2);
    r.run (6 * 48000, false);
    r.run (bar / 4, true);
    r.asked.beat = 1;
    r.run (bar / 2, true);
    CHECK (r.player.beatNow() == 0);   // not yet
    r.run (bar / 2, true);
    CHECK (r.player.beatNow() == 1);
    CHECK (r.player.beatBar() == 1);
    r.run (bar - bar / 4 - 100, true);
    CHECK (levels (r) == std::vector<int> { 11, 16, 13, 14, 15, 17, 22, 24, 23 });
    CHECK (r.of (0xc0).size() == 2);   // the kit isn't loaded again
}

TEST_CASE ("Player: drums drop out and come back on the bar, with what goes with them", "[drums]")
{
    Rendition r (capsule::beatfile::read (two));
    r.run (6 * 48000, false);
    r.asked.out = capsule::snare;
    r.run (bar - 9000, true);
    CHECK (levels (r) == std::vector<int> { 11, 16, 17 });
    CHECK (r.player.outNow() == capsule::snare);
    r.asked.out = 0;
    r.run (bar, true);   // bar 2 has a kick alone
    r.asked.out = capsule::kick | capsule::hats;
    r.run (bar, true);
    CHECK (levels (r) == std::vector<int> { 11, 16, 17, 12, 13, 14, 15 });
}

TEST_CASE ("Player: pressed too late for this bar line, a change waits for the next", "[drums]")
{
    Rendition r (capsule::beatfile::read (two));
    r.run (6 * 48000, false);
    r.run (bar - 1000, true);
    r.asked.beat = 1;
    r.run (2000, true);
    CHECK (r.player.beatNow() == 0);
    r.run (bar, true);
    CHECK (r.player.beatNow() == 1);
}

// Not a test: plays the file in DRUM_PLAYER_BEATS and writes what was sent to DRUM_PLAYER_OUT, for tools/drums/check.py.
// DRUM_PLAYER_ASKS is what is asked for before each bar, "place in the set:groups out", with spaces between. It is pressed
// in the middle of the bar before. The tempo is the first beat's own.
TEST_CASE ("Drum check: play a beat file and write down what is sent", "[.drums-file]")
{
    const auto setting = [] (const char* name) { return juce::SystemStats::getEnvironmentVariable (name, {}); };
    Rendition r (capsule::beatfile::open());
    REQUIRE (r.set.state == capsule::Set::ready);
    const auto asks = juce::StringArray::fromTokens (setting ("DRUM_PLAYER_ASKS"), " ", "");
    REQUIRE (! asks.isEmpty());
    const auto ask = [&] (int index) {
        const auto& text = asks[index];
        r.asked = { text.upToFirstOccurrenceOf (":", false, false).getIntValue(), text.fromFirstOccurrenceOf (":", false, false).getIntValue() };
    };
    ask (0);
    REQUIRE (r.asked.beat < static_cast<int> (r.set.beats.size()));
    r.bpm = r.set.beats[static_cast<std::size_t> (r.asked.beat)].bpm;
    r.run (6 * 48000, false);
    const auto start = r.now;
    const auto barLength = 240.0 / r.bpm * Rendition::rate;
    for (int index = 1; index <= asks.size(); ++index)
    {
        r.run (std::lround ((index - 0.5) * barLength) + start - r.now, true);
        if (index < asks.size())
            ask (index);
    }
    r.run (std::lround (asks.size() * barLength) + start - r.now, true);
    juce::String out;
    for (const auto& s : r.sent)
        out << juce::String (s.at - start) << " " << s.status << " " << s.first << " " << s.second << "\n";
    REQUIRE (juce::File (setting ("DRUM_PLAYER_OUT")).replaceWithText (out));
    CHECK (r.inside);
}
