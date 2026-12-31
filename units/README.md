# Units: our own sounds, running on the drumlogue

| Unit | Kind | What it is |
|---|---|---|
| `snap` | Synth, for MULTI | A short, sharp sound to play with an analogue drum, for its attack: Click, Noise, Zap, Metal |

Snap's controls, by CC on MULTI's channel (11): 16 TYPE, 17 LENGTH, 18 TONE, 19 PITCH, 20 DRIVE, 21 LEVEL.

    units/build.sh snap          builds it with Korg's SDK, in Docker, and puts snap.drmlgunit in Downloads
    units/check/check.sh snap    plays it on a pretend drumlogue. Linux only

To load it: drumlogue off, hold Record and switch on, copy the file into `Units/Synths`, eject, press YES.
If a unit ever stops the drumlogue starting properly, go back in the same way and delete the file.
