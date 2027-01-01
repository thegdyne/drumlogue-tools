# drumlogue tools

**Run a Korg drumlogue from a computer: its kits, its knobs, every hit, and synths of your own inside it.**

The idea is to capture what makes a real beat work, then have the drumlogue play it. Not a sample of it: the
pattern, how hard each hit is, and how the parts come and go over a whole track. The computer sets up the
drumlogue's own analogue and digital drums and plays them over USB. We call the captured numbers the beat's DNA.

It is made by a person and Claude working together: one listens and decides, the other writes the code, plays the
machine and measures what comes back.

## Where it's at

| | |
|---|---|
| **Playing it over USB** | Works. Every drum, a level for each hit, kit changes and knobs |
| **Playing captured beats** | Works. Follows a track's structure, switches beats on the bar, drops drums out and in |
| **Keeping time** | Measured: hits land 6 to 7.5 ms after they are sent, steady to about 0.4 ms. It sends MIDI clock too |
| **Knowing the machine** | All 64 factory kits measured, and part of the kit file format worked out |
| **Drum Player** | Works, and is still being worked on. A plugin that plays the beats from a DAW, with a Launchpad |
| **Seed Player** | Works. A plugin that plays a set of whole beats on a Roland TR-6S from a DAW, with loops, breakdowns and rolls |
| **Snap** | Works. A small synth of our own that runs on the drumlogue and adds attack to its analogue drums |
| **Matching a drum's sound to a recording** | Early. Matching by numbers alone went too far, and an ear still does it better |
| **Capturing beats** | **Not complete here.** The first stage, which finds the hits in a track, isn't in this repo yet |

So today you can play and control a drumlogue with it, play beats you write as numbers, and use what was measured.
You can't yet feed it a track and get a beat out. Two plain example beats are included. The captured ones aren't.

## Where it's going

1. **The whole capture, in the open.** A track goes in, and a beat comes out with nothing fixed by hand.
2. **The sound as well as the beat.** The same numbers set the drumlogue's knobs and mix, and shape our own synths
   layered on its analogue drums.
3. **An instrument to play live.** The kick from one beat, the snare from another, sparse to busy, fills and song
   sections, from a grid of pads. The plugin in `plugin/` does the first part of this. Song sections come next.
4. **Kits of our own,** made on the drumlogue in the spirit of classic drum machines.

The part that decides what to play knows nothing about the drumlogue, so one day it could drive something else.

## Try it

You need a drumlogue, a USB cable from its **TO HOST** port, and Python 3. It has been used on a Mac, with drumlogue
system 1.3.0. Linux should work, but hasn't been tried with this version.

**Save anything you're working on first.** Most of these load factory kit D13, and that drops unsaved changes on the
drumlogue. Nothing here saves over your kits or programs.

**Set up the drumlogue, once:**

1. Hold SHIFT and press LIVE, for GLOBAL.
2. Button 7, MIDI ROUTING: set CH to `1-12`.
3. Button 8, MIDI RX: turn PRG CHG, CC and TRANSP on.
4. Press LIVE to leave. It saves by itself.

**Then:**

    git clone https://github.com/thegdyne/drumlogue-tools
    cd drumlogue-tools
    ./drumlogue drums               every drum: quiet, medium, loud
    ./drumlogue beat                a plain test beat
    ./drumlogue play 1              an example beat, until you stop it
    ./drumlogue stop                from another terminal
    ./drumlogue turn BD decay 64    turn a knob

The first one sets up the MIDI tools it needs, which takes a minute.

`groove`, `set` and `compare` record the drumlogue first, to check that every drum is heard. They expect a MOTU M6
with the drumlogue on input 5. Without one, add `--unchecked` to the end.

## What's inside

| | |
|---|---|
| [docs/USING.md](docs/USING.md) | Every command, and what each file is for |
| [docs/MEASURED.md](docs/MEASURED.md) | The kits, the timing, and what happens when you change kits while playing |
| [docs/KIT-FILES.md](docs/KIT-FILES.md) | What is known of the kit and program files |
| [docs/REFERENCE.md](docs/REFERENCE.md) | What can be programmed on a drumlogue, and how |
| [docs/MANUAL-NOTES.md](docs/MANUAL-NOTES.md) | The manual, in short |
| [docs/CLOCK.md](docs/CLOCK.md) | Checking the clock, and lining up another instrument |
| [plugin/](plugin/README.md) | Seed Player and Drum Player: what they do and building them |
| [units/](units/README.md) | Snap: what it does, building it and loading it. And a check that any unit is light enough to leave on |

The docs are working notes, so some are rough, and they mention the gear they were made with.

## Licence

MIT, but for `plugin/`, which is AGPL v3, and `map.json`, which holds every note and control number from
[midi.guide](https://midi.guide/d/korg/drumlogue/) (CC BY-SA 4.0). Other parts used are in
[THIRD-PARTY.md](THIRD-PARTY.md). Not made or endorsed by Korg.
