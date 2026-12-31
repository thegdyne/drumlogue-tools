#pragma once

// The Launchpad's pads, by note. Each sends the number of its pad: its row, then its column, counted from the bottom left.
// The layout that sends them is rig-ctl's layouts/launchpad-mini-mk3/drum-player.json. From the top:
//
//   8     a whole beat (1 to 6), fill next bar (7), build (8)
//   7, 6  kick: from which beat (1 to 6), and sparse to busy (1 to 6). In or out is the block of four (note 77)
//   5, 4  snare, the same (note 57)
//   3, 2  hats, the same (note 37)
//   1     nothing yet
namespace capsule::pads
{
enum class Does { nothing, beat, busy, inOrOut, fill, build };

inline constexpr int everyRow = 3;

struct Pad
{
    Does does = Does::nothing;
    int row = -1;       // kick 0, snare 1, hats 2, or every one
    int column = 0;     // from 0
};

constexpr Pad read (int note) noexcept
{
    const auto line = note / 10, column = note % 10 - 1;
    if (line < 2 || line > 8 || column < 0 || column > 7)
        return {};
    if (line == 8)
        return column < 6 ? Pad { Does::beat, everyRow, column } : Pad { column == 6 ? Does::fill : Does::build, -1, 0 };
    const auto row = (7 - line) / 2;
    const bool upper = line % 2 == 1;
    if (column < 6)
        return { upper ? Does::beat : Does::busy, row, column };
    return upper && column == 6 ? Pad { Does::inOrOut, row, 0 } : Pad {};
}
}
