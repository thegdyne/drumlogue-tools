# drumlogue

Plays and controls a Korg drumlogue from the computer, over USB.

## Set up the drumlogue, once

1. Hold SHIFT and press LIVE, for GLOBAL.
2. Button 7, MIDI ROUTING: set CH to `1-12`.
3. Button 8, MIDI RX: turn PRG CHG, CC and TRANSP on.
4. Press LIVE to leave. It saves by itself.

## Use

    ./drumlogue drums               every drum: quiet, medium, loud
    ./drumlogue hit BD 100          one drum, level 1 to 127
    ./drumlogue loop CH             one drum over and over, to set its sound
    ./drumlogue loop BD --every 4 --with MULTI --swap 2
                                    two drums together, the second off and on every two bars
    ./drumlogue beat --bpm 126      a plain test beat
    ./drumlogue groove              the beats and their tempos
    ./drumlogue groove 2            play one, round and round, until Ctrl-C
    ./drumlogue play 2              a beat that looks after itself, until ./drumlogue stop
    ./drumlogue busy 4              while it plays: 1 sparse, 3 as measured, 5 busy, from the next bar
    ./drumlogue accent off          while it plays: hat levels as measured, not pulled apart (on, as it starts)
    ./drumlogue lock off            while it plays: let the hats vary (on, as it starts: the same every bar)
    ./drumlogue compare FILE 1 2    saved sounds in turn on the same bars, until ./drumlogue stop
    ./drumlogue knobs BD            what can be turned
    ./drumlogue turn BD decay 64    turn it
    ./drumlogue stop                silence
    ./drumlogue kit A02             load a program and its kit
    ./drumlogue measure A01 D16     record and measure every part of each, on the M6 (input 5)
                                    (--only MULTI redoes one part)

It uses the same MIDI tools as rig-ctl, in `~/.venvs/midi`, and sets them up if they aren't there.

`kit.json` says which drums play the kick, snare, hat and open hat (`"snare": ["SD", "CP"]` would add the clap), and which kit is the
reference. `drums`, `hit`,
`loop`, `beat`, `groove` and `play` load the reference kit first, if one is named. `--kit B11` before the command loads
another, and `--as-is` loads nothing, so that turned knobs stay turned. `python3 tools/choose.py` ranks the kits.

`dna/` holds beats, as numbers. `dna/example.json` is a plain one to start with. Your own go in `dna/private/`,
which git leaves alone. `tools/make_dna.py` makes one from a folder of measured grooves, and says
what is in it.

`play` keeps the kick and snare as measured. The smaller hits are the same every bar, or with `lock off` they
vary, using only hits from the beat's own bars. `hits.py` decides what plays, and knows nothing about the drumlogue.

While a beat plays (`set`, `groove`, `play`, `beat`, `compare`), MIDI clock goes out of a port of its own called
`drumlogue clock`, for another instrument or program to follow: 24 ticks a quarter note, one beat of them before bar 1,
so the drums start a beat after they are asked, then Start, Song Position before each later bar line, and Stop.
Bars are counted as 4/4. `tools/ticks.py` records it and checks it. macOS and Linux only.

`./drumlogue set FILE 9` plays a set of long beats with one sound, from a file holding `sound` (kit, knobs,
master) and `beats`. While it plays: `next 11` changes beat at the next bar, `out hats` / `in hats` (also `kick`,
`snare`, `all`) drop drums and bring them back, `stop` ends it. The tempo is the first beat's own and stays when you
switch; `tempo 130` changes it. A beat starts at its first bar with kick, snare
and hats; `--top` starts the first one at its beginning.

`tools/structure.py` makes the long version of a whole track from its measured hits: cleaned, on the grid.

`map.json` holds every note and CC number, from [midi.guide](https://midi.guide/d/korg/drumlogue/) (CC BY-SA 4.0),
and is the only place they are written. The rest is MIT.

`docs/kits.json` holds how loud (dB), how bright (Hz, and the share above 6 kHz) and how long (seconds) every
part of each program is at levels 30, 80 and 127. The recordings are in `~/Downloads/drumlogue-sounds`.

`compare` and `groove` first record the beat once and confirm that every drum of it is heard
(`tools/heard.py`). If one isn't, nothing is played. A beat that has passed isn't checked again. `--unchecked`
skips it, for anyone with no way to record. Two drums can silence each other: on some kits SD and HT struck
together make no sound at all.

Tests, with no drumlogue needed: `~/.venvs/midi/bin/python tests/test_drumlogue.py` (with plain `python3` the
listening tests are skipped).
