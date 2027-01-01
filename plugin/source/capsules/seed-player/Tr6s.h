#pragma once

#include <array>

// What a Roland TR-6S is sent: notes, knobs and a kit for each beat, all on channel 10. Its sounds can only be chosen by SysEx, which not
// every host passes on, so each beat's are saved on the machine as a kit beforehand.
namespace tr6s
{
struct Drum
{
    const char* name;
    int note, level;   // level: its knob
};
inline constexpr std::array<Drum, 6> drums { { { "BD", 36, 24 }, { "SD", 38, 29 }, { "LT", 43, 48 }, { "HC", 39, 60 }, { "CH", 42, 63 }, { "OH", 46, 82 } } };
inline constexpr int channel = 9;      // counted from 0
inline constexpr int firstKit = 85;    // counted from 0: kit 86 has the set's first beat, 87 its second, and so on
}
