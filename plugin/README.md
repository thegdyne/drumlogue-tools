# SeedPLYR and Drum Player

Two plugins that play beats from a file on a real drum machine, in a DAW's time. They share this folder, and it builds SeedPLYR.

## SeedPLYR

It was called Seed Player until 2 January 2027. Its id, its code and the folder its file is in are as they were, so projects still find it.

Plays a set of whole beats on a Roland TR-6S, one after another. Each beat can be looped, broken down and rolled, made sparser or
busier, and have its drums taken out and brought back.

- It makes no sound itself: it sends MIDI. Put it on an instrument track, with the TR-6S as the MIDI output after it, on channel 10.
  In Bitwig's HW Instrument: channel Keep, with MIDI Clock and Use MPE off.
- It opens a beat file, `~/.config/Seed Player/beats.json` on Linux. `BeatFile.h` in `source/capsules/seed-player/` shows what is in
  one. No beats come with it.
- Each beat's sounds are a kit saved on the TR-6S beforehand, which the file names. The plugin chooses the kit and sets the levels.
- It says where it is, for [SamplePLYR](https://github.com/thegdyne/sampleplyr) and anything else that wants to follow: just before each
  bar, a note on channel 15 (the beat's number) and one on channel 16 (the bar from 0, its 128s in the velocity). The TR-6S listens on 10.
- `tools/seed/parity.mjs` checks it against the page it was made from, `source/capsules/seed-player/sketch/`, hit for hit.

## Drum Player

To build it, take the plugin's names, codes and `CAPSULE_DIR` in `CMakeLists.txt` from commit 4534a6a.

A plugin that plays a Korg drumlogue from a DAW. It sets up the kit and the knobs, plays beats from a file in the
DAW's time, and can be played from a Launchpad Mini: the kick from one beat, the snare from another, sparse to busy,
fills and a build.

It works as a CLAP in Bitwig on Linux, and is still being worked on. "Drum Player" is a working title.

- It makes no sound itself: it sends MIDI. Put it on an instrument track, with the drumlogue as the MIDI output after it.
- It opens a beat file, `~/.config/Drum Player/beats.json` on Linux. `BeatFile.h` in `source/capsules/drum-player/`
  shows what is in one. No beats come with it.

## Build it

From this folder, after `git submodule update --init --recursive`:

    scripts/build-local.sh       a Mac: AU and VST3
    scripts/to-synth.sh          Linux: builds the CLAP and copies it to another machine

More: [docs/LINUX.md](docs/LINUX.md), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

It is made from [open-starter](https://github.com/thegdyne/open-starter), whose shared library comes with it.
Licence: AGPL v3, in [LICENSE](LICENSE).
