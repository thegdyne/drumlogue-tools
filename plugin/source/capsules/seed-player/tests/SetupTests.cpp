#include "SetupTest.h"
#include <catch2/catch_test_macros.hpp>
#include <vector>

namespace
{
struct Sent
{
    double beat;
    std::vector<int> bytes;
};

std::vector<Sent> play (int block, double beats)
{
    SetupTest test;
    test.prepare (48000.0);
    engine::HostTime time;
    test.run (time, block);
    CHECK (test.messages().empty());   // stopped, it sends nothing
    time.playing = true;
    time.bpm = 120.0;
    std::vector<Sent> all;
    for (long n = 0; n < static_cast<long> (beats * 24000); n += block)
    {
        test.run (time, block);
        for (const auto& m : test.messages())
        {
            CHECK ((m.at >= 0 && m.at < block));
            all.push_back ({ static_cast<double> (n + m.at) / 24000.0, std::vector<int> (m.bytes.begin(), m.bytes.begin() + m.size) });
        }
    }
    time.playing = false;
    test.run (time, block);
    test.run (time, block);
    CHECK (test.messages().empty());
    return all;
}
}

TEST_CASE ("TR-6S: the message that chooses a sound is the one proven on a real one", "[seed][tr6s]")
{
    static constexpr tr6s::ChooseSound proven { 0xf0, 0x41, 0x10, 0, 0, 0, 0x6d, 0x12, 0x10, 0x55, 0x11, 0, 0, 0, 4, 9, 0x7d, 0xf7 };
    CHECK (tr6s::chooseSound (85, tr6s::snare, 73) == proven);
}

TEST_CASE ("Setup test: each part is sent before it is heard, the same in any block", "[seed][tr6s]")
{
    const auto all = play (128, 32.0);
    std::vector<Sent> kicks, snares, programs, sounds;
    for (const auto& s : all)
    {
        if (s.bytes[0] == 0x99)
            (s.bytes[1] == 36 ? kicks : snares).push_back (s);
        if (s.bytes[0] == 0xc9)
            programs.push_back (s);
        if (s.bytes[0] == 0xf0)
            sounds.push_back (s);
        if (s.bytes[0] == 0xf0)
            CHECK (s.bytes.back() == 0xf7);
    }
    REQUIRE (programs.size() == 2);
    CHECK (programs[0].bytes == std::vector<int> { 0xc9, 0 });
    CHECK (programs[1].bytes == std::vector<int> { 0xc9, 85 });
    REQUIRE (kicks.size() == 8);
    CHECK (std::abs (kicks[0].beat - 8.0) < 0.001);
    REQUIRE (snares.size() == 16);
    CHECK (std::abs (snares[0].beat - 16.0) < 0.001);
    REQUIRE (sounds.size() == 2);
    CHECK (std::abs (sounds[0].beat - 15.5) < 0.001);
    CHECK (std::abs (sounds[1].beat - 23.5) < 0.001);
    CHECK (sounds[1].bytes[14] * 16 + sounds[1].bytes[15] == 25);

    // The kick's knob as it is at each kick.
    int tune = -1;
    std::vector<int> heard;
    for (const auto& s : all)
    {
        if (s.bytes[0] == 0xb9 && s.bytes[1] == 20)
            tune = s.bytes[2];
        if (s.bytes[0] == 0x99 && s.bytes[1] == 36)
            heard.push_back (tune);
    }
    CHECK (heard == std::vector<int> { 10, 120, 10, 120, 10, 120, 10, 120 });

    const auto other = play (509, 32.0);
    REQUIRE (other.size() >= all.size());
    for (std::size_t i = 0; i < all.size(); ++i)
        CHECK ((other[i].bytes == all[i].bytes && std::abs (other[i].beat - all[i].beat) < 0.001));
}
