#pragma once

#include "../../params/Params.h"

// The capsule's parameters (namespace capsule::param, the same in every capsule). Every one needs an entry in midi-map.json, beside this file.
namespace capsule::param
{
inline constexpr params::FloatParameter outputGain { "output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };

// Halfway is as the track. Energy takes its quietest hits away, or adds ones it plays elsewhere.
inline constexpr params::FloatParameter energy { "energy", "Energy", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter accents { "accents", "Accents", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::SteppedParameter rollSize { "roll_size", "Roll size", { "Tiny", "Small", "Medium", "Big", "Huge" }, 5, 2, 1 };
inline constexpr params::SteppedParameter breakdownBars { "breakdown_bars", "Breakdown lasts", { "4 bars", "8 bars", "16 bars", "32 bars" }, 4, 2, 1 };

// Roll and Breakdown are pressed, and the plugin lets go of them itself. Loop stays.
inline constexpr params::BoolParameter loop { "loop", "Loop", false, 1 };
inline constexpr params::BoolParameter breakdown { "breakdown", "Breakdown", false, 1 };
inline constexpr params::BoolParameter roll { "roll", "Roll", false, 1 };

// The set's beats, in its order. Pressed, one plays from its top, and the plugin lets go of the button itself.
inline constexpr params::BoolParameter beat1 { "beat_1", "1st beat", false, 1 };
inline constexpr params::BoolParameter beat2 { "beat_2", "2nd beat", false, 1 };
inline constexpr params::BoolParameter beat3 { "beat_3", "3rd beat", false, 1 };
inline constexpr params::BoolParameter beat4 { "beat_4", "4th beat", false, 1 };
inline constexpr params::BoolParameter beat5 { "beat_5", "5th beat", false, 1 };
inline constexpr params::BoolParameter beat6 { "beat_6", "6th beat", false, 1 };
inline constexpr params::BoolParameter beat7 { "beat_7", "7th beat", false, 1 };
inline constexpr params::BoolParameter beat8 { "beat_8", "8th beat", false, 1 };

// What is out. Kick, snare and hats take all of their group; the others only themselves, in a beat that has them.
inline constexpr params::BoolParameter kickOut { "kick_out", "Kick out", false, 1 };
inline constexpr params::BoolParameter snareOut { "snare_out", "Snare out", false, 1 };
inline constexpr params::BoolParameter hatsOut { "hats_out", "Hats out", false, 1 };
inline constexpr params::BoolParameter snare2Out { "snare_2_out", "Second snare out", false, 1 };
inline constexpr params::BoolParameter rimOut { "rim_out", "Rim out", false, 1 };
inline constexpr params::BoolParameter openHatOut { "open_hat_out", "Open hat out", false, 1 };

inline constexpr std::array beats { &beat1, &beat2, &beat3, &beat4, &beat5, &beat6, &beat7, &beat8 };
inline constexpr std::array outs { &kickOut, &snareOut, &hatsOut, &snare2Out, &rimOut, &openHatOut };   // in the order of Lane

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &outputGain, &energy, &accents };
inline constexpr std::array stepped { &rollSize, &breakdownBars };
inline constexpr std::array bools { &loop, &breakdown, &roll, &beat1, &beat2, &beat3, &beat4, &beat5, &beat6, &beat7, &beat8, &kickOut, &snareOut, &hatsOut, &snare2Out, &rimOut, &openHatOut };
}
