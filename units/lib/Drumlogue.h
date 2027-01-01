#pragma once
/* Made by make.py from machine.json. Change it there, not here. */

namespace drumlogue {

/* Facts */
constexpr float sampleRate = 48000.0f; /* Hz, published by Korg */
constexpr float blockFrames = 64.0f; /* frames, found by other people on a real one */
constexpr float clockMhz = 900.0f; /* MHz, found by other people on a real one */
constexpr float cores = 1.0f; /* found by other people on a real one */
constexpr float memoryFreeMb = 180.0f; /* MB, found by other people on a real one */
constexpr float maxControls = 24.0f; /* published by Korg */
constexpr float controlsByCc = 16.0f; /* published by Korg */

/* Limits */
constexpr float averagePercent = 15.0f; /* %, a limit or estimate we chose */
constexpr float worstPercent = 20.0f; /* %, a limit or estimate we chose */
constexpr float restPercent = 1.0f; /* %, a limit or estimate we chose */
constexpr float restSeconds = 120.0f; /* s, a limit or estimate we chose */
constexpr float leftOnHours = 8.0f; /* hours, a limit or estimate we chose */
constexpr float hissDb = -80.0f; /* dB, a limit or estimate we chose */
constexpr float cyclesPerStep = 2.0f; /* a limit or estimate we chose */

}  // namespace drumlogue
