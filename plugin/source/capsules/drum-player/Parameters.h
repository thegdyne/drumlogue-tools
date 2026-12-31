#pragma once

#include "../../params/Params.h"

// The capsule's parameters (namespace capsule::param, the same in every capsule). Every one needs an entry in midi-map.json, beside this file.
namespace capsule::param
{
inline constexpr params::FloatParameter outputGain { "output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };

// For each of kick, snare and hats: which of the file's beats it comes from, in the order of their numbers (the first time the
// fourth: beat 9 of the set it was made with), how busy ("Own" is what that track plays most), its accents (50 is the
// track's own), its sound (50 is the set's own) and whether it is out.
inline constexpr params::SteppedParameter kickBeat { "kick_beat", "Kick beat", { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 8, 3, 1 };
inline constexpr params::SteppedParameter kickBusy { "kick_busy", "Kick busy", { "Own", "1", "2", "3", "4", "5", "6" }, 7, 0, 1 };
inline constexpr params::FloatParameter kickAccents { "kick_accents", "Kick accents", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter kickLevel { "kick_level", "Kick level", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter kickTune { "kick_tune", "Kick tune", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter kickDecay { "kick_decay", "Kick decay", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::BoolParameter kickOut { "kick_out", "Kick out", false, 1 };

inline constexpr params::SteppedParameter snareBeat { "snare_beat", "Snare beat", { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 8, 3, 1 };
inline constexpr params::SteppedParameter snareBusy { "snare_busy", "Snare busy", { "Own", "1", "2", "3", "4", "5", "6" }, 7, 0, 1 };
inline constexpr params::FloatParameter snareAccents { "snare_accents", "Snare accents", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter snareLevel { "snare_level", "Snare level", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter snareTune { "snare_tune", "Snare tune", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter snareDecay { "snare_decay", "Snare decay", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::BoolParameter snareOut { "snare_out", "Snare out", false, 1 };

inline constexpr params::SteppedParameter hatsBeat { "hats_beat", "Hats beat", { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 8, 3, 1 };
inline constexpr params::SteppedParameter hatsBusy { "hats_busy", "Hats busy", { "Own", "1", "2", "3", "4", "5", "6" }, 7, 0, 1 };
inline constexpr params::FloatParameter hatsAccents { "hats_accents", "Hats accents", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter hatsLevel { "hats_level", "Hats level", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter hatsTune { "hats_tune", "Hats tune", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter hatsDecay { "hats_decay", "Hats decay", 0.0f, 100.0f, 50.0f, 1.0f, "", 1 };
inline constexpr params::BoolParameter hatsOut { "hats_out", "Hats out", false, 1 };

// The fills on bars 8 and 16: none, the kick's own beat's, or one from the list of them all.
inline constexpr params::SteppedParameter fill8 { "fill_8", "Fill on 8", { "None", "Own", "Fill 1", "Fill 2", "Fill 3", "Fill 4", "Fill 5", "Fill 6", "Fill 7", "Fill 8", "Fill 9", "Fill 10", "Fill 11", "Fill 12", "Fill 13", "Fill 14", "Fill 15", "Fill 16", "Fill 17", "Fill 18", "Fill 19", "Fill 20", "Fill 21", "Fill 22" }, 24, 1, 1 };
inline constexpr params::SteppedParameter fill16 { "fill_16", "Fill on 16", { "None", "Own", "Fill 1", "Fill 2", "Fill 3", "Fill 4", "Fill 5", "Fill 6", "Fill 7", "Fill 8", "Fill 9", "Fill 10", "Fill 11", "Fill 12", "Fill 13", "Fill 14", "Fill 15", "Fill 16", "Fill 17", "Fill 18", "Fill 19", "Fill 20", "Fill 21", "Fill 22" }, 24, 1, 1 };
// Pressed, and the plugin lets go of them itself.
inline constexpr params::BoolParameter fillNow { "fill_now", "Fill next bar", false, 1 };
inline constexpr params::BoolParameter build { "build", "Build", false, 1 };

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &outputGain, &kickAccents, &kickLevel, &kickTune, &kickDecay, &snareAccents, &snareLevel, &snareTune, &snareDecay, &hatsAccents, &hatsLevel, &hatsTune, &hatsDecay };
inline constexpr std::array stepped { &kickBeat, &kickBusy, &snareBeat, &snareBusy, &hatsBeat, &hatsBusy, &fill8, &fill16 };
inline constexpr std::array bools { &kickOut, &snareOut, &hatsOut, &fillNow, &build };
}
