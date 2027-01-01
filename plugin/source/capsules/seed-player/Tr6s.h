#pragma once

#include <array>
#include <cstdint>
#include <span>

// What a Roland TR-6S is sent. Its sounds are chosen by SysEx, which Roland hasn't published: the places are as worked out by
// https://github.com/LeaveTheCapital/tr6s-studio (MIT).
namespace tr6s
{
struct Drum
{
    int place;   // in the kit
    int note, tune, decay, level;
};
inline constexpr Drum kick { 0, 36, 20, 23, 24 }, snare { 1, 38, 25, 28, 29 };
inline constexpr int blankKit = 85;   // 86 on its screen. Its changes are gone when it is switched off, unless they are saved on it

using ChooseSound = std::array<std::uint8_t, 18>;

// The message that gives one drum of a kit another sound. That sound comes in full up, so its level has to follow it.
constexpr ChooseSound chooseSound (int kit, const Drum& drum, int sound) noexcept
{
    const auto four = [&] (int shift) { return static_cast<std::uint8_t> ((sound >> shift) & 15); };
    ChooseSound m { 0xf0, 0x41, 0x10, 0, 0, 0, 0x6d, 0x12,
        0x10, static_cast<std::uint8_t> (kit), static_cast<std::uint8_t> (0x10 + drum.place), 0,
        four (12), four (8), four (4), four (0), 0, 0xf7 };
    int sum = 0;
    for (std::size_t i = 8; i < 16; ++i)
        sum += m[i];
    m[16] = static_cast<std::uint8_t> ((128 - (sum & 127)) & 127);
    return m;
}
}
