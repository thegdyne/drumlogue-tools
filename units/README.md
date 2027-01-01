# Units: our own sounds, running on the drumlogue

| Unit | Kind | What it is |
|---|---|---|
| `snap` | Synth, for MULTI | A short, sharp sound to play with an analogue drum, for its attack: Click, Noise, Zap, Metal |

Snap's controls, by CC on MULTI's channel (11): 16 TYPE, 17 LENGTH, 18 TONE, 19 PITCH, 20 DRIVE, 21 LEVEL.

    units/build.sh snap                       builds it with Korg's SDK, in Docker, checks it, and puts snap.drmlgunit in Downloads
    units/check.sh ~/Downloads/some.drmlgunit checks any finished unit: old or new, ours or not
    units/check.sh --prove                    tests the check itself, on units made to be bad
    units/check/check.sh snap                 only plays Snap, and can save what it sounds like. Linux only

To load it: drumlogue off, hold Record and switch on, copy the file into `Units/Synths`, eject, press YES.
If a unit ever stops the drumlogue starting properly, go back in the same way and delete the file.

## The check: is it safe to leave on?

The drumlogue calls a unit 750 times a second for as long as it is switched on, played or not. A unit that always works
keeps the chip busy all day, in a case with no vents that users say gets hot. So **no unit reaches Downloads until it
has passed**. What it has to do:

| | The limit |
|---|---|
| **Nobody playing** | Uses 1% of the chip or less within two minutes, however its controls were left, and with the drums' own hiss coming into an effect |
| **Left on** | After eight hours it works no harder than at the start |
| **Played hard** | 15% or less on average, 20% at its worst moment |
| **Behind your back** | No threads, timers or files, and no asking for more memory |

The limits are in [lib/machine.json](lib/machine.json), and are ours, not Korg's. The check counts the unit's work on an
imitated chip, so the percentages are estimates until one unit has been timed on a real drumlogue. **A pass means light and
able to rest. It doesn't prove a temperature.** The first run makes the imitated chip, which takes a few minutes.

## Making one that rests

| File | What it is for |
|---|---|
| [lib/machine.json](lib/machine.json) | Every number about the drumlogue, with where it came from. Change one here, then run `units/lib/make.py` |
| `lib/Drumlogue.h` | The same numbers for a unit to compile against. Made, so don't edit it |
| [lib/Rest.h](lib/Rest.h) | Stops a unit working once its sound has died away. How to use it is at the top |

`build.sh` puts `lib/` in with the unit, so a unit writes `#include "lib/Rest.h"`.
