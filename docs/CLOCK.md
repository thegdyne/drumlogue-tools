# The clock: checking it, and measuring what follows it

While a beat plays, MIDI clock goes out of the port `drumlogue clock` (README.md). In the other instrument or program,
take clock, Start, Stop and Song Position from that port.

Python is `~/.venvs/midi/bin/python` below; `./drumlogue` makes it the first time.

## Is the clock right?
Start this, then play any beat. It ends at Stop.

    ~/.venvs/midi/bin/python tools/ticks.py NAME

It says how many ticks came, any missing, how steady each tempo was, and whether every Song Position was right.

## Where does the other instrument land against the drums?
1. The drumlogue's output into input 5 of the M6, the computer's sound out of the M6, INPUT and PLAYBACK mix knob in
   the middle.
2. In the other instrument, a short sharp sound (a pluck) playing this figure every two bars, on these 16ths counted
   from 0: 0 2 4 8 10 12 16 18 24 26 28. Or put your own figure in `FIGURE` in `tools/against.py`. Keep it dry: no
   echo or reverb.
3. Start the recording, and within a few seconds play the test beat (a hat on every beat) from another terminal:

        ~/.venvs/midi/bin/python tools/against.py record NAME 130
        ./drumlogue set tools/hats-on-beat.json 1

4. `./drumlogue stop` when it has finished.

It prints the offset (plus is the other instrument late), its spread, the drift, and whether its bar 1 is on the drums'.
Correct the offset in the other instrument's delay setting and record again. Takes are kept in `drumlogue-sounds/clock/`
in Downloads; `against.py measure NAME` reads one again, and a number after it tries that many ms more delay.

`tools/timing.py` measures the drums alone, with and without the clock.

## On Linux, on the M920
Not tried. Check these first:
- The interface's name and channels: `INTERFACE` in `hear.py`, and `DRUMS`, `OTHER`, `MIX` at the top of
  `tools/against.py`. On the Mac's M6 they are 5 (the drumlogue), 7 (computer sound alone) and 9 (the M6's mix of
  inputs and computer sound, lined up to the sample with input 5). Linux may number them otherwise, or not offer them:
  play something and see which channels carry it.
- Without a channel like 9, the offset is between the drums' input and the computer's own playback, not as heard.
