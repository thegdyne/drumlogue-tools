#include "../SetupTest.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

// The setup test (SetupTest.h), played as a host would: what is sent, on which channel, when, and in which order.
namespace
{
constexpr double rate = 48000.0;

struct Sent
{
    long at;   // samples since the first block
    int status, first, second, size;
};

struct Host
{
    capsule::SetupTest test;
    std::vector<Sent> sent;
    long now = 0;
    double beat = 0.0;

    Host() { test.prepare (rate); }

    void run (double seconds, bool playing, double bpm, int block)
    {
        for (const auto end = now + std::lround (seconds * rate); now < end; now += block)
        {
            engine::HostTime time;
            time.playing = playing;
            time.bpm = bpm;
            time.beats = beat;
            test.run (time, block);
            std::vector<Sent> these;
            for (const auto& m : test.messages())
            {
                REQUIRE (m.at >= 0);
                REQUIRE (m.at < block);
                these.push_back ({ now + m.at, m.bytes[0], m.bytes[1], m.bytes[2], m.size });
            }
            // As juce::MidiBuffer keeps them: by sample, and as they came within one.
            std::stable_sort (these.begin(), these.end(), [] (const Sent& a, const Sent& b) { return a.at < b.at; });
            sent.insert (sent.end(), these.begin(), these.end());
            if (playing)
                beat += block * bpm / 60.0 / rate;
        }
    }

    std::vector<Sent> of (int status) const
    {
        std::vector<Sent> found;
        std::copy_if (sent.begin(), sent.end(), std::back_inserter (found), [&] (const Sent& s) { return s.status == status; });
        return found;
    }
};
}

TEST_CASE ("Setup test: stopped, the first kit goes out once and nothing plays", "[drums]")
{
    Host host;
    host.run (3.0, false, 128.0, 128);
    const auto programs = host.of (0xc0);
    REQUIRE (programs.size() == 1);
    CHECK (programs[0].first == 30);   // B15
    CHECK (programs[0].size == 2);
    CHECK (host.of (0x90).empty());
    CHECK (host.of (0x94).empty());
}

TEST_CASE ("Setup test: every hit is there once, on its sample, whatever the tempo and block", "[drums]")
{
    for (const auto bpm : { 90.0, 128.57, 174.3 })
        for (const auto block : { 64, 128, 441, 1024 })
        {
            Host host;
            host.run (1.0, false, bpm, block);
            const auto start = host.now;
            host.run (24.0 * 60.0 / bpm + 1.0, true, bpm, block);
            const auto kicks = host.of (0x90), hats = host.of (0x94);
            REQUIRE (kicks.size() >= 24);
            REQUIRE (hats.size() >= 24);
            const auto beat = 60.0 / bpm * rate;
            for (std::size_t i = 0; i < 24; ++i)
            {
                CHECK (std::abs (static_cast<double> (kicks[i].at - start) - static_cast<double> (i) * beat) <= 1.5);
                CHECK (std::abs (static_cast<double> (hats[i].at - start) - (static_cast<double> (i) + 0.5) * beat) <= 1.5);
            }
        }
}

TEST_CASE ("Setup test: kits and knobs go out in order, 60 ms before their bar, and never on E01", "[drums]")
{
    Host host;
    host.run (1.0, false, 120.0, 128);
    host.sent.clear();
    const auto start = host.now;
    host.run (12.5, true, 120.0, 128);   // 25 beats: round once, and into the next
    const auto programs = host.of (0xc0);
    REQUIRE (programs.size() == 3);
    const auto due = [&] (double beat) { return start + std::lround ((beat * 0.5 - 0.06) * rate); };
    const std::vector<int> kits { 60, 60, 30 };
    const std::vector<double> beats { 8.0, 16.0, 24.0 };
    for (std::size_t i = 0; i < 3; ++i)
    {
        CHECK (programs[i].first == kits[i]);
        CHECK (std::abs (programs[i].at - due (beats[i])) <= 2);
    }
    // Bar 5: the knobs straight after the program, on the same sample. Bar 6: one knob, no program.
    const auto tunes = [&] {
        std::vector<Sent> found;
        for (const auto& s : host.of (0xb0))
            if (s.first == 20)
                found.push_back (s);
        return found;
    }();
    REQUIRE (tunes.size() == 2);
    CHECK (tunes[0].at == programs[1].at);
    CHECK (tunes[0].second == 127);
    CHECK (std::abs (tunes[1].at - due (20.0)) <= 2);
    CHECK (tunes[1].second == 0);
    const auto position = [&] (int status, int first, int from) {
        for (std::size_t i = static_cast<std::size_t> (from); i < host.sent.size(); ++i)
            if (host.sent[i].status == status && host.sent[i].first == first)
                return static_cast<int> (i);
        return -1;
    };
    const auto second = position (0xc0, 60, position (0xc0, 60, 0) + 1);
    CHECK (position (0xb0, 20, 0) > second);
    for (const auto& p : programs)
        CHECK (p.first != 64);
}

TEST_CASE ("Setup test: every note is let go after 50 ms, and at Stop", "[drums]")
{
    Host host;
    host.run (1.0, false, 128.0, 128);
    host.run (5.0, true, 128.0, 128);
    host.run (0.5, false, 128.0, 128);
    for (const auto channel : { 0, 4 })
    {
        const auto on = host.of (0x90 | channel), off = host.of (0x80 | channel);
        REQUIRE (on.size() == off.size());
        for (std::size_t i = 0; i < on.size(); ++i)
        {
            CHECK (off[i].at > on[i].at);
            CHECK (off[i].at - on[i].at <= 2400);
        }
    }
}

TEST_CASE ("Setup test: started in the middle, the right setup goes out before anything plays", "[drums]")
{
    Host host;
    host.run (1.0, false, 128.0, 128);
    host.sent.clear();
    host.beat = 16.0;
    const auto start = host.now;
    host.run (1.0, true, 128.0, 128);
    REQUIRE (host.of (0xc0).size() == 1);
    CHECK (host.of (0xc0)[0].at == start);
    CHECK (host.of (0xc0)[0].first == 60);
    REQUIRE (! host.of (0x94).empty());
    CHECK (host.of (0x90).front().at - start >= 2880);
}
