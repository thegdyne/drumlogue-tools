#include "Player.h"
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <map>

namespace
{
using namespace capsule;
struct Sent
{
    long at;
    int status, first, second;
    bool operator== (const Sent&) const = default;
};
struct Press
{
    double beat;
    int which;
};

// Two short made-up beats: 2 bars, then 3, with a second snare and an open hat in the second.
Set small()
{
    return beatfile::read (R"({ "beats": {
        "9": { "bpm": 128.5, "bars": 2, "clean": { "kick": [[1, 0, 110], [17, 0, 110]], "hat": [[3, 0, 60], [32, 0.2, 60]] },
               "tr6s": { "levels": { "BD": 79, "CH": 50 }, "loud": { "BD": [-40, -30, -25], "CH": [-50, -42, -38] }, "plays": { "kick": [["BD", 0]], "hat": [["CH", 0]] },
                         "closest": { "hat": { "levels": { "CH": 61 } } } } },
        "4": { "bpm": 133, "bars": 3, "clean": { "kick": [[1, 0, 120]], "snare": [[5, 0, 100], [37, 0, 100]], "snare 2": [[9, 0, 90]], "open hat": [[1, -0.3, 80], [17, -0.3, 80]] },
               "tr6s": { "levels": { "BD": 70, "SD": 71, "HC": 72, "LT": 73, "OH": 74 }, "plays": { "kick": [["BD", 0]], "snare": [["SD", 0], ["HC", -3]], "snare 2": [["LT", 0]], "open hat": [["OH", 0]] } } } } })");
}

struct Run
{
    Set set;
    Player player;
    engine::HostTime time;
    Player::Asked asked;
    std::vector<Sent> all;
    long sample = 0;
    double beat = 0.0, bpm = 120.0;
    explicit Run (Set s) : set (std::move (s)) { player.prepare (48000.0, &set); time.bpm = bpm; }
    void block (int samples)
    {
        time.beats = beat;
        player.run (time, asked, samples);
        asked.beat = -1;
        asked.roll = asked.breakdown = false;
        int last = 0;
        for (const auto& m : player.messages())
        {
            REQUIRE ((m.at >= last && m.at < samples));
            last = m.at;
            all.push_back ({ sample + m.at, m.bytes[0], m.bytes[1], m.size == 3 ? m.bytes[2] : -1 });
        }
        sample += samples;
        if (time.playing)
            beat += samples * bpm / 60.0 / 48000.0;
    }
    void play (double until, int samples = 128)
    {
        time.playing = true;
        while (beat < until - 1.0e-9)
            block (samples);
    }
    void stop (int blocks = 20)
    {
        time.playing = false;
        for (int i = 0; i < blocks; ++i)
            block (128);
    }
    std::vector<Sent> only (int status) const
    {
        std::vector<Sent> list;
        for (const auto& s : all)
            if (s.status == status)
                list.push_back (s);
        return list;
    }
};
constexpr int on = 0x99, off = 0x89, knob = 0xb9, program = 0xc9;
}

TEST_CASE ("SeedPLYR: the file is read in its own order, with the closest sounds", "[seed]")
{
    const auto set = small();
    REQUIRE (set.state == Set::ready);
    REQUIRE (set.beats.size() == 2);
    CHECK (set.beats[0].number == 9);
    CHECK (set.beats[1].number == 4);
    CHECK (set.beats[0].levels == std::array<int, 6> { 79, -1, -1, -1, 61, -1 });
    CHECK (set.beats[1].extra == std::array<bool, 6> { false, false, false, true, false, false });   // its open hat is its only hat
    CHECK (beatfile::read ("{").state == Set::unreadable);
    CHECK (beatfile::read (R"({ "beats": { "9": { "bpm": 120, "bars": 1, "clean": {} } } })").state == Set::unreadable);
    CHECK (beatfile::read (R"({ "beats": {} })").state == Set::noBeat);
    CHECK (set.beats[0].kit == 86);
    CHECK (set.beats[1].kit == 87);
}

TEST_CASE ("SeedPLYR: the file can give the order, and each beat's kit", "[seed]")
{
    const std::string beat = R"({ "bpm": 120, "bars": 1, "clean": { "kick": [[1, 0, 110]] }, "tr6s": { "plays": { "kick": [["BD", 0]] } } })";
    const auto with = [&] (const std::string& order) { return beatfile::read (R"({ "set": )" + order + R"(, "beats": { "3": )" + beat + R"(, "5": )" + beat + "} }"); };
    const auto set = with ("[[5, 91], [3, 88]]");
    REQUIRE (set.beats.size() == 2);
    CHECK ((set.beats[0].number == 5 && set.beats[0].kit == 91));
    CHECK ((set.beats[1].number == 3 && set.beats[1].kit == 88));
    CHECK (with ("[[6, 91]]").state == Set::unreadable);    // no such beat
    CHECK (with ("[[5, 0]]").state == Set::unreadable);

    Run r (set);
    r.stop (400);
    r.play (4.5);
    const auto kits = r.only (program);
    REQUIRE (kits.size() == 2);
    CHECK ((kits[0].first == 90 && kits[1].first == 87));
}

TEST_CASE ("SeedPLYR: whole beats in a row, each with its kit just before it, then silence", "[seed]")
{
    for (const int samples : { 64, 128, 509, 2048 })
    {
        Run r (small());
        r.stop (samples == 64 ? 800 : 400);   // over a second: the first kit goes out while stopped
        REQUIRE (r.only (program).size() == 1);
        CHECK (r.only (program)[0].first == 85);
        const auto start = r.sample;
        r.all.clear();
        r.play (28.0, samples);

        const auto kits = r.only (program);
        REQUIRE (kits.size() == 1);
        CHECK (kits[0].first == 86);
        CHECK (std::abs (kits[0].at - start - (8 * 24000 - 1440)) <= 1);   // 30 ms before the second beat
        std::vector<long> kicks;
        for (const auto& s : r.only (on))
            if (s.first == 36)
                kicks.push_back (s.at - start);
        REQUIRE (kicks.size() == 3);
        CHECK ((std::abs (kicks[0]) <= 1 && std::abs (kicks[1] - 96000) <= 1 && std::abs (kicks[2] - 192000) <= 1));
        for (const auto& s : r.only (on))
            CHECK (s.at - start < 5 * 96000);      // five bars, and no more
        CHECK (r.only (on).size() == r.only (off).size());
        CHECK (r.player.place().over);
        // The new kit's levels, three times, and before its first hit the first time.
        // Each time a little off first: the machine passes over a level it thinks it has already.
        std::vector<Sent> levels;
        for (const auto& s : r.only (knob))
            if (s.first == 29)
                levels.push_back ({ s.at - start, s.status, s.first, s.second });
        REQUIRE (levels.size() == 6);
        CHECK ((levels[1].at < 192000 && levels[2].at > 192000));
        for (std::size_t i = 0; i < 6; i += 2)
        {
            CHECK (levels[i].second == 81);
            CHECK (levels[i + 1].second == 71);
            CHECK (levels[i].at < levels[i + 1].at);
        }
        // A hit ahead of the new beat's first bar comes on its line, with its own kit.
        long open = -1;
        for (const auto& s : r.only (on))
            if (s.first == 46 && open < 0)
                open = s.at - start;
        CHECK (std::abs (open - 192000) <= 1);
    }
}

TEST_CASE ("SeedPLYR: stopped, it is silent, and play starts again", "[seed]")
{
    Run r (small());
    r.stop (400);
    r.play (9.0);
    CHECK (r.player.place().beat == 1);
    r.all.clear();
    r.stop (2000);
    CHECK (r.only (on).empty());
    CHECK (r.only (program).empty());          // its kit is on, and a fader moved by hand stays where it is
    for (const auto& s : r.all)
        CHECK ((s.status == off || s.status == program || s.status == knob));
    r.all.clear();
    r.beat = 0.0;
    r.play (0.5);
    REQUIRE (! r.only (on).empty());
    CHECK (r.only (on)[0].second > 0);
    CHECK (r.player.place().beat == 1);        // the beat it was stopped in, from its top
    r.play (20.0);
    CHECK (r.player.place().over);
    r.stop();
    CHECK (r.player.place().beat == 0);        // after the last, the set again
    CHECK (r.player.kitNow() == 85);           // and its kit
    r.beat = 0.0;
    r.all.clear();
    r.play (1.0);
    CHECK (r.only (program).empty());
}

TEST_CASE ("SeedPLYR: a beat pressed plays from its top at the next quarter note", "[seed]")
{
    Run r (small());
    r.stop (400);
    const auto start = r.sample;
    r.play (2.4);
    r.asked.beat = 1;
    r.all.clear();
    r.play (8.0);
    const auto kits = r.only (program);
    REQUIRE (kits.size() == 1);
    CHECK (std::abs (kits[0].at - start - (3 * 24000 - 1440)) <= 1);
    CHECK (r.player.place().beat == 1);
    CHECK (r.player.place().bar == 1);         // it took over in the host bar it was pressed in
    for (const auto& s : r.only (on))
        CHECK (s.at - start >= 3 * 24000 - 1);
    // Pressed too late for the next quarter, it takes the one after.
    Run q (small());
    q.stop (400);
    const auto from = q.sample;
    q.play (2.99);
    q.asked.beat = 1;
    q.all.clear();
    q.play (8.0);
    REQUIRE (q.only (program).size() == 1);
    CHECK (std::abs (q.only (program)[0].at - from - (4 * 24000 - 1440)) <= 1);
}

TEST_CASE ("SeedPLYR: drums out and in at once, and one of a pair alone", "[seed]")
{
    const auto hits = [] (std::initializer_list<int> out) {
        Run r (small());
        r.stop (400);
        for (const auto lane : out)
            r.asked.out[static_cast<std::size_t> (lane)] = true;
        r.play (20.0);
        std::map<int, int> count;
        for (const auto& s : r.only (on))
            ++count[s.first];
        return count;
    };
    CHECK (hits ({}) == std::map<int, int> { { 36, 3 }, { 42, 2 }, { 46, 2 }, { 38, 2 }, { 39, 2 }, { 43, 1 } });
    CHECK (hits ({ laneSnare }) == std::map<int, int> { { 36, 3 }, { 42, 2 }, { 46, 2 } });
    CHECK (hits ({ laneSnare2 }) == std::map<int, int> { { 36, 3 }, { 42, 2 }, { 46, 2 }, { 38, 2 }, { 39, 2 } });
    CHECK (hits ({ laneOpenHat }).at (46) == 2);   // there it is the beat's only hat: the Hats button is for it
}

TEST_CASE ("SeedPLYR: where the host jumps, the track goes on from the next bar line", "[seed]")
{
    Run r (small());
    r.stop (400);
    r.play (4.0);                  // one bar of the first beat
    r.beat = 40.0;
    r.play (40.5);
    CHECK (r.player.place().beat == 0);
    CHECK (r.player.place().bar == 1);
    r.beat = 2.0;                  // in the middle of a bar: silent until the line
    r.all.clear();
    r.play (3.9);
    CHECK (r.only (on).empty());
    r.play (4.5);
    CHECK (r.player.place().beat == 1);
    CHECK (r.player.place().bar == 0);
}

TEST_CASE ("SeedPLYR: a loop goes round two bars, and the track goes on where it was left", "[seed]")
{
    Run r (small());
    r.stop (400);
    r.play (8.5);
    r.asked.loop = true;
    r.play (60.0);
    CHECK (r.player.isLoop());
    CHECK (r.player.place().beat == 1);
    CHECK (! r.player.place().over);
    r.asked.loop = false;
    r.play (64.5);
    CHECK (! r.player.isLoop());
    CHECK (r.player.place().beat == 1);
    r.play (90.0);
    CHECK (r.player.place().over);
}

TEST_CASE ("SeedPLYR: a breakdown has no kick, ends with a roll, and lands on the 1", "[seed]")
{
    Run r (small());
    r.stop (400);
    r.asked.loop = true;
    r.asked.breakdownBars = 4;
    const auto start = r.sample;
    r.play (7.5);
    r.asked.breakdown = true;
    r.play (8.5);
    CHECK (r.player.place().left == 4);
    r.play (23.9);
    CHECK (r.player.place().left == 1);
    r.play (24.5);
    CHECK (r.player.place().left == 0);
    int kicks = 0;
    bool lands = false;
    for (const auto& s : r.only (on))
    {
        const auto at = static_cast<double> (s.at - start) / 24000.0;
        kicks += at > 7.9 && at < 23.9 && s.first == 36;
        lands = lands || (s.first == 36 && std::abs (at - 24.0) < 0.001);
    }
    CHECK (kicks == 0);
    CHECK (lands);
}

TEST_CASE ("SeedPLYR: pressed after the set is over, a beat starts on the next bar line", "[seed]")
{
    Run r (small());
    r.stop (400);
    r.play (25.2);
    REQUIRE (r.player.place().over);
    r.asked.roll = r.asked.breakdown = true;
    r.play (26.0);
    CHECK (r.player.place().over);
    r.all.clear();
    const auto from = r.sample;
    r.asked.beat = 0;
    r.play (29.0);
    CHECK (! r.player.place().over);
    CHECK (r.player.place().beat == 0);
    REQUIRE (! r.only (on).empty());
    CHECK (std::abs (r.only (on)[0].at - from - 48000) < 130);
}

TEST_CASE ("SeedPLYR: says which beat and bar is next, just before it, on channels of their own", "[seed]")
{
    constexpr int beatOn = 0x9e, barOn = 0x9f;
    for (const int samples : { 64, 509 })
    {
        Run r (small());
        r.stop (400);
        const auto start = r.sample;
        r.play (28.0, samples);
        const auto beats = r.only (beatOn), bars = r.only (barOn);
        REQUIRE (beats.size() == 5);                 // two bars of 9, three of 4, and nothing after the set
        REQUIRE (bars.size() == 5);
        for (std::size_t i = 0; i < 5; ++i)
        {
            CHECK (beats[i].first == (i < 2 ? 9 : 4));
            CHECK (bars[i].first == static_cast<int> (i < 2 ? i : i - 2));
            CHECK (bars[i].second == 1);
            const auto line = static_cast<long> (i) * 96000;
            CHECK (std::abs (bars[i].at - start - std::max (0L, line - 1440)) <= 1);   // 30 ms before, or at once when play starts
        }
        CHECK (r.only (0x8e).size() == 5);
        CHECK (r.only (0x8f).size() == 5);
    }
    // Another beat in the middle of a bar is said there and then. A loop says nothing, and neither does a breakdown.
    Run r (small());
    r.stop (400);
    r.play (1.0);
    r.asked.beat = 1;
    r.play (3.5);
    REQUIRE (r.only (beatOn).size() == 2);
    CHECK (r.only (beatOn)[1].first == 4);
    r.asked.loop = true;
    r.play (4.5);
    const auto many = r.only (barOn).size();
    r.play (30.0);
    CHECK (r.only (barOn).size() <= many + 1);
    r.stop();
    CHECK (r.only (barOn).size() == r.only (0x8f).size());
}

// For tools/seed/parity.mjs: the whole of SEED_PLAYER_BEATS at 120, every message. SEED_PLAYER_PRESSES: "step what value", one to a line,
// each pressed a tenth of a step after that one
TEST_CASE ("SeedPLYR: writes what it sends for a real file", "[.seed-file]")
{
    auto set = beatfile::open();
    REQUIRE (set.state == Set::ready);
    Run r (std::move (set));
    r.stop (400);
    const auto start = r.sample;
    std::ifstream presses (std::getenv ("SEED_PLAYER_PRESSES"));
    long step = 0;
    std::string what;
    double value = 0.0;
    while (presses >> step >> what >> value)
    {
        r.play ((static_cast<double> (step) + 0.1) / 4.0);
        if (what == "beat") r.asked.beat = static_cast<int> (value);
        if (what == "roll") r.asked.roll = true;
        if (what == "breakdown") r.asked.breakdown = true;
        if (what == "loop") r.asked.loop = value > 0.0;
        if (what == "energy") r.asked.energy = value;
        if (what == "accents") r.asked.accents = value;
        if (what == "size") r.asked.rollSize = static_cast<int> (value);
        if (what == "rest") r.asked.breakdownBars = static_cast<int> (value);
        if (what.starts_with ("out")) r.asked.out[static_cast<std::size_t> (what[3] - '0')] = value > 0.0;
    }
    std::ofstream out (std::getenv ("SEED_PLAYER_OUT"));
    for (const auto& s : r.all)
        out << s.at - start << ' ' << s.status << ' ' << s.first << ' ' << s.second << '\n';
}
