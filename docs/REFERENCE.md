# Reference: what can be programmed on the Korg drumlogue

30 Dec 2026. Each fact is marked: **K** Korg, **C** other people's code and measurements, **?** not known, **Claude** worked
out or suggested. MIDI in multi channel mode is proven on the real one. The rest isn't.

## The short answer

| Want | Can we? | How |
|---|---|---|
| Play every part, with a level for each hit | Yes. How much level changes the sound: ? | Notes with velocity 1 to 127 |
| Turn its knobs from our engine | Yes, 66 controls in single channel mode, 179 in multi | CC |
| Control the master effect | **Multi channel mode only** | CC 46 to 61 on part 12 |
| Change kit and effects together | Yes, by changing program. How cleanly: ? | Program change |
| Choose a sample, effect or synth directly | **No CC for it** | Program change, or a selector inside our own unit |
| Our own synths and effects on it | Yes, 24 of each kind | logue SDK, C++ |
| Our own samples | Yes, 128 user, about 32 MB in all | USB drive mode |
| Write its patterns and kits from a computer | Not officially. File format is undocumented | See Files |
| Load new units or samples while it runs | Not officially: needs USB mode and a restart | See Borg |

**Recommendation (Claude):** play it live over USB in multi channel mode. Our engine keeps the patterns, the drumlogue keeps the sounds. Own units later.

## 1. MIDI

### Two modes, two different maps
Set in GLOBAL, MIDI ROUTING, CH. **The same CC means different things in each.** CC 24 is kick Level in single and kick Sweep in multi.

| | Single channel (factory) | Multi channel |
|---|---|---|
| Channels | 1 | 12 in a row, 1 to 12 by default. Can start anywhere and wraps past 16 |
| Which part plays | By note number | By channel, any note |
| Per part | Tune, decay, level, a few more | Adds pan, reverb send, delay send, sweep, sample start and end |
| Our synth's controls on CC | First 4 | First 16 |
| Delay / reverb controls | First 3 / 4 | First 16 of each |
| Master effect | None | First 16 |

Multi is the one to use (Claude). It takes 12 of the 16 channels, so keep the UC4, MIDImix and Launchpad off its port.

### Notes, single channel (K)
BD 36, RS 37, CP 39, **SD 40**, CH 42, LT 45, OH 46, HT 50, SP1 52, SP2 53, MULTI 55.

### Channels, multi (K)

| Ch | Part | CC (as well as 7 level, 10 pan, 91 reverb send, 92 delay send) |
|---|---|---|
| 1 | BD | 20 tune, 21 drive, 22 attack, 23 decay, 24 sweep, 25 sweep time, 26 hold |
| 2 | SD | 25 tune, 26 snappy level, 27 snappy decay, 28 decay, 29 tone |
| 3 | LT | 46 tune, 47 detune, 48 decay, 49 sweep, 50 attack, 51 drive |
| 4 | HT | 50 tune, 51 detune, 52 decay, 53 sweep, 54 attack, 55 drive |
| 5 | CH | 61 tune, 62 decay, 63 attack, 80 start, 81 end |
| 6 | OH | 80 tune, 81 decay, 82 attack, 83 start, 85 end |
| 7 | RS | 55 tune, 56 decay, 57 start, 58 end |
| 8 | CP | 58 tune, 59 decay, 60 attack, 61 start, 62 end |
| 9 | SP1 | 102 tune, 103 attack, 104 decay, 105 start, 106 end |
| 10 | SP2 | 106 tune, 107 attack, 108 decay, 109 start, 110 end |
| 11 | MULTI | our synth 16 to 31; VPM 108 to 115; noise 116 to 119 |
| 12 | Effects | 7 master volume; delay 12 to 27; master effect 46 to 61; reverb 85, 86, 87, 89, 90, 102 to 112; returns 44 and 83; delay to reverb 45; reverb level 91; delay level 92 |

- Level is 14-bit: CC 7 with CC 39 for the fine part.
- Only MULTI follows the pitch of the note. Korg says true polyphony on it works only over MIDI, not from its own sequencer.
- Panic: CC 120 and 123.

### No CC found for
Sample, kit, effect or synth choice; filter, bit reduction and drive on the sample parts; mute; groove; loop; chain; steps; our units' controls 17 to 24.

### Settings to check before testing
- MIDI RX: CC on, PRG CHG on, TRANSP on.
- CLOCK SOURCE: AUTO follows us; INT ignores our clock.
- ROUTE has only USB+MIDI or USB.
- Auto Power Off is on by default, after 4 hours. Turn it off for playing live.
- Firmware 1.3.0 (Jan 2025, the newest found). It fixed program change picking the wrong program, and effects not staying in sync with outside MIDI. **Update before testing either.**

### Timing
- **Use USB, not the DIN socket (Claude).** On DIN a note takes 0.96 ms. In multi mode, 11 hits together spread over about 10.6 ms: an audible smear.
- One player's rough test over USB gave about 5 ms from note to sound (C). Others complain it starts late when a sequencer starts it. Jitter: ?
- Playing notes ourselves avoids the late start: its own sequencer never runs. It may still need our clock, for effects in time.
- A constant delay can be corrected by sending early. Jitter can't. So jitter is the number to measure.

### Program change
128 programs. A program holds its pattern and motion, its choice of kit, and the effects' settings. On the panel a change can be instant or queued to the end of the bar or pattern. Which of these program change uses, and whether delay and reverb tails are cut: ?

## 2. Our own units (logue SDK)

### What we can make (K)

| Kind | Gets | Gives | Folder |
|---|---|---|---|
| Synth | Notes, velocity, pitch bend, pressure | Stereo | `Units/Synths` |
| Delay | Stereo send | Stereo | `Units/DelayFXs` |
| Reverb | Stereo send | Stereo | `Units/ReverbFXs` |
| Master effect | **4 channels: the mix, and a sidechain** | Stereo | `Units/MasterFXs` |

- One of each kind runs at a time. Up to 24 of each loaded.
- 24 controls each, on 6 pages of 4. Names up to 12 letters, unit name up to 13. Values can show as words or small 16 x 16 pictures.
- 48 kHz, 32-bit float. A unit is told the tempo, but not start, stop or position.
- Presets inside a unit are allowed.
- Every part has its own sidechain amount, so a master effect of ours can duck or gate from any mix of drums.
- **Every unit can read every sample on the machine**, straight from memory. So a slicer or granular player over his own samples is possible as a synth, delay or master effect.

### How much power there is

| | | |
|---|---|---|
| Processor | One ARM Cortex-A7 core, 900 MHz | C |
| Memory | 256 MB, about 180 free | C |
| Block | 64 samples, 1.33 ms | C |
| Whole budget | About 18,750 processor steps a sample, **shared by everything**: its own parts, all effects, MIDI, screen | Claude |

What others got:
- One synth measured on the real machine: about 130 µs of each 1333. A second synth at once caused dropouts (C).
- A Mutable Elements port: 9% (C, simulated).
- Two-voice wavetable synth: 7% (C, simulated). It was four times slower until sine and power functions were taken out of the audio loop.
- Clouds, its reverb and Braids have all been ported.
- A Roland SC-55 player only fitted with its chorus and reverb off.

**Rule of thumb (Claude): keep one unit under 15 to 20%, as three more can run beside it.** Memory isn't the problem, the processor is.

### Heat, and being left on
- It has no vents, and users report no heatsink. One got very hot in 30 minutes with delay and reverb loaded and nothing playing. Others have run for hours without trouble. Nobody measured a temperature (C).
- Effects are said to run all the time, even at zero send (C).
- A system report from a real one shows no temperature reading, so a unit can't watch the heat, and probably nothing slows the chip when it is hot (C).
- So what we control is how much our units work, above all when nobody is playing. `units/check.sh` measures it, and `units/build.sh` won't give out a unit that fails: see [units/README.md](../units/README.md).

### Will code written for a computer run on it?
**Not as it is. It would need work, part by part.**
- The SDK's compiler is GCC 6.5, from 2018, set to C++14. Our DSP library is C++20, and hardly any of it compiles as C++14.
- Most of our maths is in `double`. This chip's fast unit (NEON) only does `float`.
- Sines, exponentials and tanh are slow here if run for every sample.
- The machine doesn't round tiny values to zero by itself (C). Fading tails get slow unless we do it.
- Two ways: rewrite a part in plain C++14 and `float`, or try a newer compiler aimed at the same chip. The second is untried, and would have to match its old system library (glibc 2.24).
- Best first port (Claude): a small bit crusher. No memory needed, and useful as a master effect.

### Many effects, changed live
There is no CC to choose an effect, but there is one for our own unit's controls. So **one master effect unit holding several effects, with control 1 as the selector (part 12, CC 46)**. Nothing in the SDK stops it, and there is memory for it. Same for a synth (part 11, CC 16) and a delay (part 12, CC 12).
- Put everything we perform with in the first 16 controls. 17 to 24 can't be reached by CC.
- Crossfade between effects, or it clicks. Both run during the fade, so the budget is for two.

### Building one
On his Mac, in Docker. Korg's setup has an ARM version, so it should run natively on Apple silicon (not tried).

```
git clone https://github.com/korginc/logue-sdk.git
cd logue-sdk
docker/build_image.sh
docker/run_cmd.sh build drumlogue/dummy-synth
```

Copy `platform/drumlogue/dummy-*`, then edit `header.c` (name, controls) and `unit.cc`. The result is a `.drmlgunit` file. Put it on with Record held at power on. Units load in name order at start, so number them.

There is also a route from Pure Data patches, with no C++: boochow's hvcc_drumlogue.

**A crash in our unit takes down the whole instrument until it is switched off and on (C).** So nothing untried goes on it before playing live.

## 3. Samples
- `Samples/`, named `001_name.wav` to `128_name.wav`. **Files that break the naming rule are deleted by the machine (K).**
- Its own format is 48 kHz, 32-bit float. Others are converted at start-up, which makes starting slower. So we should make them in that format.
- About 32 MB in all (reviews). As 32-bit mono, that is roughly 170 seconds. Whether 16-bit files save space once loaded: ?
- A sample part plays about 4 seconds at most, as its envelope is 2 up and 2 down. A synth unit of ours has no such limit.
- An `Expansion` folder inside `Samples` is a second bank of up to 128.
- **Easy for us to automate:** make, trim, convert, number and check a whole set in one script. Useful, with little risk (Claude).
- Start and End are on CC in multi mode. So one long sample holding many hits, with Start moved before each note, could give many sounds on one part. ? whether Start is read in time for the next note, and 128 positions is coarse.

## 4. Files: kits and programs
- In USB mode it shows `Kits`, `Programs`, `Samples`, `Units`. Files are `.drmlgkit` and `.drmlgprog`, and Korg's own sound packs install by copying them, so **copying works**.
- **Writing our own is not documented.** One person reports a container marked `KORGDLOG` with a checksum (C). No one was found who has published the layout, or a kit editor.
- The way in: save two kits that differ by one knob, compare the files, repeat. A job for Claude Code on his Mac.
- What it would give: kits made by script, and one program for each combination of sample set and effects, picked by program change.
- System exclusive: the chart says Korg messages are supported, but Korg has published no format for them.
- **Copy the whole drive to the Mac before anything else.**

## 5. Borg: extending it while it runs
https://github.com/rgrvmusic/borg (MIT, not from Korg, updated 17 Dec 2026). A synth unit that restarts the drumlogue's own program with extensions loaded. Its author says a power cycle undoes it.

It adds what Korg leaves out: changing incoming notes and velocity, custom system exclusive messages, our own screen pages, and switching between whole sets of kits, samples and units on a USB stick.

**Not for playing live yet (Claude).** It is new, one person's work, and it changes the running system. Its author marks the second synth module very unreliable. Its `exec` module runs any command sent over MIDI, so leave that one off. Worth a look later for the USB stick sets.

## 6. Tests on the real one, in order

| # | Test | Settles |
|---|---|---|
| 1 | Copy the whole USB drive to the Mac. Note the firmware version | Safety |
| 2 | Each part at velocity 20, 60, 100, 127, recorded | Do accents come through, and on which parts |
| 3 | 1000 even notes over USB from the M920, recorded | Delay and jitter |
| 4 | All 11 parts at once, USB and DIN | Smear |
| 5 | Fast CC on several parts while notes play | Steps in the sound, late notes |
| 6 | Program change during a long reverb tail | Can we change kits live |
| 7 | Move Start, then play at once | Many sounds on one part |
| 8 | Two kits, one knob apart, files compared | Can we write kits |
| 9 | A small unit of ours as a master effect, timed | What our library costs |

1 to 6 come first. 2 to 4 are one session with the MOTU, and a script can do the playing and measuring. 7 to 9 can wait.

## Fits the engine
- The drumlogue is one entry in the engine's list of instruments: `map.json` is that entry.
- Ratchets, chance, swing and lateness are ours to send, as notes at exact times. Its own (chance, ratchets 2 to 4, offset, groove) are only for its own sequencer.
- Build and drop: master effect filter, sends and decays by CC are all in reach. Dropping a part out is simply not sending its notes.
- Four separate outputs besides the main pair, one part each. So kick, or our MULTI synth, could go through Rack.

## Sources
- Korg manual E4: https://www.korg.com/us/support/download/product/0/894/ (MIDI charts pp. 60 and 61, USB pp. 53 to 56, effects pp. 39 to 44)
- Korg SDK: https://github.com/korginc/logue-sdk/tree/main/platform/drumlogue and https://www.korg.com/us/products/drums/drumlogue/sdk.php
- CC table: https://midi.guide/d/korg/drumlogue/ (CC BY-SA 4.0). All numbers match the copy of Korg's charts in SpeakingColors/drumlogue-linux-controller. Neither was tested on a real one. **Ranges are assumed 0 to 127: Korg doesn't print them.**
- Inside the machine: cldmnky/drumlogue-units (`drusys`), rgrvmusic/borg
- Ports and tools: boochow/eurorack_drumlogue, boochow/hvcc_drumlogue, DanielMajid/squall_reverb_drumlogue, sscheidl/drumlogue_fx_units, rgrvmusic/fluyt, all on GitHub. Check each licence before using code: fluyt is GPL 3
- Sample limits: Sound On Sound's review, https://www.soundonsound.com/reviews/korg-drumlogue
- Timing: Gearspace's drumlogue thread, page 28. Hearsay, so measure it
- Unit list: https://korginc.github.io/logue-sdk/unit-index/
