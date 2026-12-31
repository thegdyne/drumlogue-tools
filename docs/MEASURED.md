# What the kits measure like

30 Dec 2026, all 64 factory programs, A01 to D16, recorded from OUTPUT L/MONO into input 5 of the M6. The numbers
are in `kits.json`. MONO only, so anything panned is heard summed.

## How much level changes each part
dB louder at velocity 127 than at 30, over the kits (middle value, and the range), and how far under the kick the
part sits at 127 (middle value).

| Part | 30 to 127 | Range | Under the kick |
|---|---|---|---|
| BD | 14 | 9 to 16 | 0 |
| SD | 16 | 10 to 20 | 5 |
| LT | 18 | 11 to 22 | 6 |
| HT | 17 | 10 to 23 | 9 |
| CH | 12 | 1 to 12 | 18 |
| OH | 12 | 2 to 12 | 19 |
| RS | 12 | 2 to 12 | 18 |
| CP | 11 | 0 to 12 | 16 |
| SP1 | 12 | 1 to 12 | 17 |
| SP2 | 12 | 0 to 13 | 16 |
| MULTI | 12 | 3 to 14 | 16 |

So accents work: strongly on the four analogue drums, 12 dB on the rest, and hardly at all on a few kits.

## The closed hats are weak
Typically 18 dB under the kick, and on A01 and B14 about 27 to 28 dB. **CC 7 on the CH channel sets the level
outright**, in place of the kit's: 64 is about the same as A01's kit, 127 is 12 dB above it. D13's is already at full.

## Which parts are quiet, and why
Every kick, snare and closed hat was heard. C05 has OH and SP2 turned to nothing in the kit, and SP1 and HT nearly
so. D13 and D15 have no HT to speak of. MULTI is heard on all 64 once it is held long enough (see MANUAL-NOTES).

## Choosing a kit
`python3 tools/choose.py` scores hat brightness, hat level, a short hat and a short kick. Best: **B11, D13, B15**.
These are numbers, not taste. **D13 is the reference for now, not chosen.** Groove 2 on each is in `~/Downloads/drumlogue-sounds/choose/`. He has not said.

## Timing, over USB (`tools/timing.py`, D13)
| | Late | Spread (sd) | Worst from the middle |
|---|---|---|---|
| 200 closed hats | 6.3 ms | 0.39 ms | 0.69 ms |
| Closed hat sent first of 11 | 7.3 ms | 0.39 ms | 0.71 ms |
| Closed hat sent last of 11 | 7.5 ms | 0.40 ms | 0.78 ms |
| All 11 together | 7.3 ms | 0.33 ms | 0.61 ms |

- The spread lies evenly across 1.3 ms: it looks like the machine acting at the start of its next block of 64 samples.
  We can't do better than that, and the sending adds under 0.05 ms.
- "Late" is good to about 1 ms, as each take finds its own start. So the three hat rows don't show a real difference:
  **11 at once smear by less than we can measure.** For the burst, the other ten were set to level 0.
- The card's clock and the computer's differ by about 90 parts in a million (taken away as a straight line).

## With the MIDI clock going (`tools/timing.py`, D13)
200 closed hats: spread sd 0.51 ms without the clock and 0.39 ms with it; the later batches, clock off, 0.38. So the
clock makes no difference that shows.

## A synth following the clock (`tools/against.py`)
A plucked riff in a web browser on the same Mac, played out through the M6, against a hat on every beat at 128.57.
- It came 1.3 to 1.5 ms early in three takes, one after reloading the page. Its delay setting was raised by 1.4 ms.
- Then, over 2 minutes: offset -0.01 ms, spread sd 1.17, 1% to 99% -4.41 to +1.84. All 350 notes heard, on bar 1.
  30 s stretches ran from -0.25 to +0.16 ms. The spread includes the drums' own and that of finding a note's start.
- The clock over those 2 minutes: sd 0.06 ms, with one tick 4.7 ms late.
- In one start of ten the synth left out the first note of bar 1.
- Not measured: a long run, or the browser behind another window or in another tab.

## Changing kit and turning knobs while playing (`tools/changes.py`)
- **A program change is immediate.** It doesn't wait for a bar. A hit sent straight after it already has the new kit.
- **No hit is lost**, at any spacing, up to a change on every 16th at 126.
- **Send it 15 ms ahead of the hit.** A hit sent less than 10 ms after a change is late, by up to 7 ms.
- **It silences what is ringing.** A tom and a snare tail were gone within a few tenths of a second. A long sample
  (A07 SP2) faded over about 2 seconds instead. Delay and reverb were not tested apart from the drums.
- **Loading the program already loaded** cuts nothing, and does put turned knobs back.
- **CC reaches a hit sent straight after it** (20 of 20). Messages just before a hit delay it: 16 by 0.15 ms,
  64 by 0.6 ms, 256 by 3.2 ms. So up to about 64 knob moves on a step are free.
