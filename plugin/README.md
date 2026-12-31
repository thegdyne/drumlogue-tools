# Drum Player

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
