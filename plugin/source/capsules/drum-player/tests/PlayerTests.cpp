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

namespace
{
// Beat 9 has eight bars: two that go round three times, then a busier two. Bar 6 is a fill, once.
// Beat 2 is one bar of kick and hat, with no snare anywhere.
const char* const two = R"({ "sound": { "kit": "D13", "knobs": { "BD": { "decay": 60 }, "CH": { "level": 80 } } }, "beats": {
  "9": { "bpm": 120, "bars": 12, "clean": {
    "kick": [[1,0,100],[17,0,101], [33,0,100],[49,0,101], [65,0,100],[81,0,101], [97,0,100],[113,0,101],[115,0,80],[117,0,80],[119,0,80], [129,0,100],[135,0,90],[145,0,101], [161,0,100],[167,0,90],[177,0,101]],
    "snare": [[5,0,110],[21,0,110], [37,0,110],[53,0,110], [69,0,110],[85,0,110], [101,0,110], [133,0,110],[149,0,110], [165,0,110],[181,0,110]],
    "hat": [[3,0,60],[7,0,120],[19,0,60], [35,0,60],[39,0,120],[51,0,60], [67,0,60],[71,0,120],[83,0,60], [99,0,60],[103,0,120], [131,0,60],[135,0,120],[147,0,60], [163,0,60],[167,0,120],[179,0,60]] } },
  "2": { "bpm": 128, "bars": 4, "clean": { "kick": [[1,0,50],[17,0,50],[33,0,50],[49,0,50]], "snare": [], "hat": [[3,0,51],[19,0,51],[35,0,51],[51,0,51]] } } } })";

struct Played : Rendition
{
    Played() : Rendition (capsule::beatfile::read (two))
    {
        for (auto& row : asked.rows)
            row.beat = 1;
        run (6 * 48000, false);
        sent.clear();
        start = now;
    }
    // The hits of one bar of the song, as "channel:step:level".
    std::string heard (long which) const
    {
        std::string text;
        for (const auto& s : of (0x90))
            if (const auto at = s.at - start; at >= which * bar && at < (which + 1) * bar)
                text += std::to_string (s.status & 15) + ":" + std::to_string ((at - which * bar + 3000) / 6000) + ":" + std::to_string (s.second) + " ";
        return text;
    }
    long start = 0;
};
const std::string barA = "0:0:100 4:2:60 1:4:110 4:6:120 ", barB = "0:0:101 4:2:60 1:4:110 ";
}

TEST_CASE ("Patterns: what a track repeats is found, from sparse to busy, and its fill is kept apart", "[drums]")
{
    const auto set = capsule::beatfile::read (two);
    REQUIRE (set.beats.size() == 2);
    const auto& nine = set.beats[1];
    REQUIRE (nine.ladders[0].size() == 2);
    CHECK (nine.ladders[0][0].count == 2);
    CHECK (nine.ladders[0][1].count == 3);
    CHECK (nine.usual[0] == 0);
    CHECK (nine.ladders[1].size() == 1);
    CHECK (nine.fills == std::vector<int> { 7 });
    CHECK (set.beats[0].ladders[1].empty());
}

TEST_CASE ("Player: the bars go round, with the beat's own fill on 8 and 16", "[drums]")
{
    Played r;
    r.run (17 * bar, true);
    CHECK (r.heard (0) == barA);
    CHECK (r.heard (1) == barB);
    CHECK (r.heard (6) == barA);
    CHECK (r.heard (7) == "0:0:101 0:2:80 0:4:80 0:6:80 ");
    CHECK (r.heard (15) == r.heard (7));
    CHECK (r.heard (16) == barA);
    CHECK (r.of (0xb0).empty());   // no knob was touched
    CHECK (r.inside);
}

TEST_CASE ("Player: every hit once, on its sample, whatever the block", "[drums]")
{
    for (const auto block : { 1, 64, 441, 1024 })
    {
        Played r;
        r.block = block;
        r.run (3 * bar - 100, true);
        const std::vector<long> steps { 0, 2, 4, 6, 16, 18, 20, 32, 34, 36, 38 };
        const auto hits = r.of (0x90);
        REQUIRE (hits.size() == steps.size());
        for (std::size_t i = 0; i < hits.size(); ++i)
            CHECK (std::abs (hits[i].at - r.start - steps[i] * 6000) <= 1);
        CHECK (r.inside);
    }
}

TEST_CASE ("Player: each drum has its own beat, pattern and accents, from the next bar", "[drums]")
{
    Played r;
    r.run (bar / 2, true);
    r.asked.rows[0].busy = 2;
    r.asked.rows[2].beat = 0;
    r.run (bar / 2, true);
    r.run (bar, true);
    CHECK (r.heard (0) == barA);
    CHECK (r.heard (1) == "0:0:101 4:2:51 1:4:110 ");
    r.asked.rows[2] = { 1, 0, false, 0.0f, {} };
    r.asked.rows[2].sound = { 50.0f, 50.0f, 50.0f };
    r.run (bar / 2, true);
    r.run (bar * 2, true);
    CHECK (r.heard (4 - 1) == "0:0:101 4:2:60 1:4:110 ");
    CHECK (r.heard (2) == "0:0:100 4:2:51 1:4:110 0:6:90 ");
    r.run (bar, true);
    CHECK (r.heard (4) == "0:0:100 4:2:120 1:4:110 0:6:90 4:6:120 ");   // all even
}

TEST_CASE ("Player: drums drop out, a build lands on the line, and everything is back in", "[drums]")
{
    Played r;
    r.asked.fills = { 0, 0 };
    r.asked.rows[1].out = true;
    r.run (bar / 2, true);
    r.asked.build = true;
    r.run (200, true);
    r.asked.build = false;
    r.run (7 * bar - 200, true);
    CHECK (r.heard (0) == "0:0:100 4:2:60 4:6:120 ");
    CHECK (r.heard (1) == "4:2:60 ");          // the kick is out while it climbs
    CHECK (r.heard (6) == "4:2:60 4:6:120 ");
    CHECK (r.player.now()->building == 1);
    r.run (bar, true);
    CHECK (r.player.takeLanding());
    r.asked.rows[1].out = false;
    r.run (bar, true);
    CHECK (r.heard (8) == barA);
}

TEST_CASE ("Player: a fill comes on the next bar when it is asked for, once", "[drums]")
{
    Played r;
    r.run (bar / 2, true);
    r.asked.fillNow = true;
    r.run (3 * bar, true);   // held down all the while
    CHECK (r.heard (1) == "0:0:101 0:2:80 0:4:80 0:6:80 ");
    CHECK (r.heard (2) == barA);
}

TEST_CASE ("Player: a knob in the middle is the set's own, and turns from there", "[drums]")
{
    Played r;
    r.asked.rows[0].sound[2] = 100.0f;   // the kick's decay, 60 in the set
    r.asked.rows[2].sound[0] = 25.0f;    // the hats' level, 80 in the set
    r.asked.rows[0].sound[1] = 0.0f;     // the kick's tune, not in the set
    r.run (4800, true);
    const auto turned = r.of (0xb0);
    REQUIRE (turned.size() == 3);
    CHECK ((turned[0].status == 0xb0 && turned[0].first == 20 && turned[0].second == 0));
    CHECK ((turned[1].status == 0xb0 && turned[1].first == 23 && turned[1].second == 127));
    CHECK ((turned[2].status == 0xb4 && turned[2].first == 7 && turned[2].second == 40));
    r.sent.clear();
    r.asked.rows[0].sound[2] = 50.0f;
    r.run (4800, true);
    REQUIRE (r.of (0xb0).size() == 1);
    CHECK (r.of (0xb0)[0].second == 60);
    // Stopped, the kit is loaded again, and the knobs that aren't in the middle go back to where they were left.
    r.sent.clear();
    r.run (2 * 48000, false);
    CHECK (r.of (0xc0).size() == 1);
    CHECK (r.sent.back().second == 40);
}

TEST_CASE ("Player: a knob the set has no value for goes back to the kit's own, while it plays", "[drums]")
{
    Played r;
    r.asked.rows[0].sound[1] = 0.0f;    // the kick's tune, not in the set
    r.asked.rows[2].sound[0] = 25.0f;   // the hats' level, which is
    r.run (4800, true);
    r.sent.clear();
    r.asked.rows[0].sound[1] = 50.0f;
    r.run (4800, true);
    CHECK (r.of (0xc0).empty());        // it may only be passing through
    r.run (4800, true);
    REQUIRE (r.of (0xc0).size() == 1);
    CHECK (r.of (0xc0)[0].first == 60);
    CHECK (r.of (0xb0).back().second == 40);   // the hats' level stays where it was put
    for (const auto& s : r.of (0xb0))
        CHECK (s.first != 120);                // nothing ringing is cut
    r.run (48000, true);
    CHECK (r.of (0xc0).size() == 1);
}

TEST_CASE ("Patterns: one with an empty bar is left out, unless it is what the track plays most", "[drums]")
{
    // Hats: a bar of nothing then a bar of two, twice, and a steady pattern three times.
    const auto set = capsule::beatfile::read (R"({ "sound": { "kit": "D13", "knobs": {} }, "beats": { "9": { "bpm": 120, "bars": 10, "clean": {
        "kick": [[1,0,100],[33,0,100],[65,0,100],[97,0,100],[129,0,100]],
        "snare": [[5,0,100]],
        "hat": [[19,0,60],[23,0,60], [51,0,60],[55,0,60], [65,0,60],[69,0,60],[81,0,60], [97,0,60],[101,0,60],[113,0,60], [129,0,60],[133,0,60],[145,0,60]] } } } })");
    REQUIRE (set.state == capsule::Set::ready);
    REQUIRE (set.beats[0].ladders[2].size() == 1);
    CHECK (set.beats[0].ladders[2][0].count == 3);
    CHECK (set.beats[0].ladders[0].size() == 1);   // a kick every other bar is this track's own
}

TEST_CASE ("Player: moved into the middle of a bar, it waits for the next one; every note is let go", "[drums]")
{
    Played r;
    r.run (bar, true);
    r.sent.clear();
    r.beat = 9.0;
    const auto from = r.now;
    r.run (2 * bar, true);
    REQUIRE (! r.of (0x90).empty());
    CHECK (r.of (0x90).front().at - from == 3 * 24000);
    r.run (4800, false);
    CHECK (r.of (0x90).size() == r.of (0x80).size());
}

// Not a test: plays the file in DRUM_PLAYER_BEATS and writes down what was sent to DRUM_PLAYER_OUT, for check.py and
// parity.mjs in tools/drums. DRUM_PLAYER_ASKS has what is asked before each bar, with a space between bars, and commas between:
// for kick, snare and hats the beat's place, busy, out and accents, then the fills on 8 and 16, fill now, and build.
TEST_CASE ("Drum check: play a beat file and write down what is sent", "[.drums-file]")
{
    const auto setting = [] (const char* name) { return juce::SystemStats::getEnvironmentVariable (name, {}); };
    Rendition r (capsule::beatfile::open());
    REQUIRE (r.set.state == capsule::Set::ready);
    juce::String out;
    for (const auto& beat : r.set.beats)
    {
        out << "beat " << beat.number << " bars " << static_cast<int> (beat.bars.size());
        for (std::size_t row = 0; row < 3; ++row)
        {
            out << (row == 0 ? " kick" : row == 1 ? " snare" : " hats");
            for (const auto& pattern : beat.ladders[row])
                out << " " << pattern.count << "x" << pattern.times;
            out << " usual " << beat.usual[row] + 1;
        }
        out << " fills " << static_cast<int> (beat.fills.size()) << "\n";
    }
    const auto asks = juce::StringArray::fromTokens (setting ("DRUM_PLAYER_ASKS"), " ", "");
    r.run (6 * 48000, false);
    const auto start = r.now;
    const auto barLength = 240.0 / r.bpm * Rendition::rate;
    const auto ask = [&] (int index) {
        const auto words = juce::StringArray::fromTokens (asks[index], ",", "");
        REQUIRE (words.size() == 16);
        for (int row = 0; row < 3; ++row)
        {
            auto& a = r.asked.rows[static_cast<std::size_t> (row)];
            a.beat = words[row * 4].getIntValue();
            a.busy = words[row * 4 + 1].getIntValue();
            a.out = words[row * 4 + 2].getIntValue() != 0;
            a.accents = words[row * 4 + 3].getFloatValue();
        }
        r.asked.fills = { words[12].getIntValue(), words[13].getIntValue() };
        r.asked.fillNow = words[14].getIntValue() != 0;
        r.asked.build = words[15].getIntValue() != 0;
    };
    if (! asks.isEmpty())
        ask (0);
    for (int index = 0; index < asks.size(); ++index)
    {
        // Pressed in the middle of the bar before, and let go again.
        const auto middle = std::lround ((index + 0.5) * barLength) + start;
        r.run (middle - r.now, true);
        if (const auto* plan = r.player.now())
        {
            out << "bar " << index;
            for (const auto& row : plan->rows)
                out << " " << row.beat << " " << (row.out ? -1 : row.bar);
            out << " " << plan->building << "\n";
        }
        r.player.takeLanding();
        r.asked.fillNow = r.asked.build = false;
        r.run (std::min<long> (2000, static_cast<long> (barLength / 8.0)), true);
        if (index + 1 < asks.size())
            ask (index + 1);
    }
    r.run (std::lround (asks.size() * barLength) + start - r.now, true);
    for (const auto& s : r.sent)
        out << "sent " << juce::String (s.at - start) << " " << s.status << " " << s.first << " " << s.second << "\n";
    REQUIRE (juce::File (setting ("DRUM_PLAYER_OUT")).replaceWithText (out));
    CHECK (r.inside);
}
