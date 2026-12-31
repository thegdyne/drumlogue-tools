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
    const auto song = capsule::beatfile::read (madeUp, "9");
    REQUIRE (song.state == capsule::Song::ready);
    CHECK (song.program == 60);
    REQUIRE (song.turns.size() == 4);
    CHECK (song.turns[0].cc == 20);
    CHECK (song.turns[2].channel == 4);
    CHECK (song.turns[3].channel == 11);
    CHECK (song.turns[3].cc == 7);
    CHECK (song.bars.size() == 3);
    CHECK (song.back == 1);
}

TEST_CASE ("Beat file: what it doesn't understand is not played, and E01 is never loaded", "[drums]")
{
    using capsule::Song;
    const juce::String text (madeUp);
    const auto state = [] (const juce::String& t) { return capsule::beatfile::read (t, "9").state; };
    CHECK (state ("{ nonsense") == Song::unreadable);
    CHECK (state (text.replace ("D13", "E01")) == Song::unreadable);
    CHECK (state (text.replace ("D13", "J13")) == Song::unreadable);
    CHECK (state (text.replace ("\"tune\"", "\"tuna\"")) == Song::unreadable);
    CHECK (state (text.replace ("\"rim\"", "\"cowbell\"")) == Song::unreadable);
    CHECK (state (text.replace ("\"9\"", "\"11\"")) == Song::noBeat);
}

TEST_CASE ("Player: the setup goes out while stopped, the program first, and never while it plays", "[drums]")
{
    Rendition r (capsule::beatfile::read (madeUp, "9"));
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
        Rendition r (capsule::beatfile::read (madeUp, "9"));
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
    Rendition r (capsule::beatfile::read (madeUp, "9"));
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

// Not a test: plays the file in DRUM_PLAYER_BEATS for DRUM_PLAYER_BARS bars at its own tempo, and writes what was sent to
// DRUM_PLAYER_OUT, for tools/drums/check.py.
TEST_CASE ("Drum check: play a beat file and write down what is sent", "[.drums-file]")
{
    const auto setting = [] (const char* name) { return juce::SystemStats::getEnvironmentVariable (name, {}); };
    Rendition r (capsule::beatfile::open());
    REQUIRE (r.song.state == capsule::Song::ready);
    r.bpm = r.song.bpm;
    r.run (6 * 48000, false);
    const auto start = r.now;
    const auto bars = setting ("DRUM_PLAYER_BARS").getIntValue();
    REQUIRE (bars > 0);
    r.run (std::lround (bars * 240.0 / r.bpm * Rendition::rate), true);
    juce::String out;
    for (const auto& s : r.sent)
        out << juce::String (s.at - start) << " " << s.status << " " << s.first << " " << s.second << "\n";
    REQUIRE (juce::File (setting ("DRUM_PLAYER_OUT")).replaceWithText (out));
    CHECK (r.inside);
}
