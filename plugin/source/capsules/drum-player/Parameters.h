#pragma once

#include "../../params/Params.h"

// The capsule's parameters (namespace capsule::param, the same in every capsule). Every one needs an entry in midi-map.json, beside this file.
namespace capsule::param
{
inline constexpr params::FloatParameter outputGain { "output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };

// Which of the file's beats, in the order of their numbers. The first time, the fourth: beat 9 of the set it was made with.
inline constexpr params::SteppedParameter beat { "beat", "Beat", { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 8, 3, 1 };
inline constexpr params::BoolParameter kickOut { "kick_out", "Kick out", false, 1 };
inline constexpr params::BoolParameter snareOut { "snare_out", "Snare out", false, 1 };
inline constexpr params::BoolParameter hatsOut { "hats_out", "Hats out", false, 1 };

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &outputGain };
inline constexpr std::array stepped { &beat };
inline constexpr std::array bools { &kickOut, &snareOut, &hatsOut };
}
