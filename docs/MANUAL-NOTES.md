# Manual notes: Korg drumlogue

Our own words, from Korg's owner's manual E4 (62 pages, published Feb 2025), read in full on 30 Dec 2026.
Where these and the real machine disagree, the machine is right: correct the notes. CC numbers are in
`map.json`, and the MIDI summary is in [REFERENCE.md](REFERENCE.md).

## Shape of the machine
- 11 voices: BD, SD, LT, HT (analogue, each with a short sample layered for the attack), CH, OH, RS, CP
  (samples), SP1, SP2 (samples), MULTI (one of VPM, NOISE or USER synth at a time).
- **Kit:** the sound settings of every part, and the mixer levels. 128 of them, A01 to H16.
- **Program:** pattern, motion, tempo, effect settings and *which kit* it uses. 128. A01 to D16 are factory, each
  with the kit of the same number. E to H are empty ("Init Program"); **E01 is Gareth's.**
- Signal: each part has pan, delay send, reverb send, master effect on or bypass, and sidechain send. Delay and
  reverb are sends; the master effect is in line on the mix. Delay can also feed reverb.
- **Anything edited and not saved is lost when another program is loaded or the power goes off.**

## Panel
- **Mixer knobs**, one per part: level, saved with the kit.
- **Kit knobs:** BD decay, tune, drive. SD decay, tune, snappy. Toms decay, tune, detune (HT with SHIFT). CH, OH
  and clap decay. SP1 attack, decay, tune (SP2 with SHIFT). VOLUME: main out and headphones only. TEMPO 56.0 to
  240.0. TIME (held). MUTE (held, plus 1 to 13).
- **Buttons 1 to 16:** BD, SD, LT, HT, CH, OH, RS, CP, SP1, SP2, VPM, NOISE, USER, DELAY, REVERB, MASTER.
- Display, four **parameter knobs**, PAGE up and down, < (YES) and > (NO), PLAY, REC.
- PROGRAM SELECT, PROGRAM SAVE, KIT SELECT, KIT SAVE, PART, SHIFT, LIVE, CHAIN, LOOP, STEP, ACCENT, MOTION.
- Back: power (hold), DC 9V, USB TO DEVICE (a controller), USB TO HOST (the computer), MIDI in and out, SYNC in
  and out, AUDIO IN, AUDIO OUT 1 to 4, OUTPUT L/MONO and R, headphones.

## What he might have to press
| To | Press |
|---|---|
| Get out of anything | LIVE |
| Edit a part | hold PART, press its button (1 to 16). Then parameter knobs 1 to 4, PAGE for more |
| Pick the MULTI source | hold PART, press VPM, NOISE or USER |
| Load a program | PROGRAM SELECT, knobs 1 and 4 (or buttons 1 to 16 in the bank), PROGRAM SELECT again |
| Load a kit | KIT SELECT, the same way |
| Load at the end of the bar | hold SHIFT while pressing SELECT |
| Save a program (only on his yes) | PROGRAM SAVE, knobs 2 and 4, PROGRAM SAVE again. NO cancels |
| Save a kit (only on his yes) | KIT SAVE, the same way |
| Settings | hold SHIFT, press LIVE (GLOBAL). Settings save themselves. LIVE leaves |
| Play or stop its own pattern | PLAY. SHIFT and PLAY pauses |
| USB drive mode | power on holding REC. Eject on the Mac first, then PLAY to leave |
| Factory reset (never for us) | power on holding SHIFT and REC |

## Sound settings, by part
`CUTOFF` everywhere is one knob for both filters: low-pass at L0 to L99.5%, THRU in the middle, high-pass at
H0.5 to H100%. `RESON` is 0 to 100%, and high settings can ring on. Kit knobs run 0 to 1023.
**Mix, on every part:** PAN L100 to R100; DELAY, REVERB and SIDECH 0 to 100%; MASTER on or bypass. SPREAD
(stereo width) on every part except BD, LT and HT.

| Part | Kit knobs | Sound select | Parameters |
|---|---|---|---|
| BD | decay, tune, drive | TRANSIENT 01 to 16 | SWEEP, SW.TIME 0-100%; HOLD 0-3; ATTACK (level of the transient) 0-100%; CUTOFF; RESON |
| SD | decay, tune, snappy decay | SNAPPY TYPE 01 to 09 | TONE, SNAP.LV 0-100%; CUTOFF; RESON |
| LT, HT | decay, tune, detune | LAYER 01 to 10 | SWEEP, ATTACK (level of the layer) 0-100%; CUTOFF; RESON; DRIVE off, low, high |
| CH, OH, CP | decay | BANK, SAMPLE | TUNE -24 to +24; ATTACK 0-100%; START, END 0-100%; CUTOFF; RESON; REDUX; DRIVE 0-100% |
| RS | none | BANK, SAMPLE | as above, with DECAY in place of ATTACK |
| SP1, SP2 | attack, decay, tune (-24 to +24) | BANK, SAMPLE | START, END; CUTOFF; RESON; REDUX; DRIVE |

Sample banks: CH, OH, RS, CP (16 each), MISC (64), USER and EXP (128 each).

### MULTI
- **VPM:** preset Default, Oct., Half, Fourth, Air, Creep, Throat, Harsh. NOTE C-1 to G9; INDEX 0-100%; RATIO 1/4,
  1/2, 3/4, 1 to 16x; NOISE 0-100%; EG AR, ASR, GATE; ATTACK, RELEASE 0-100%; IDX MOD -100 to 100%.
- **NOISE:** algorithm LPF2, LPF4, BPF2, BPF4, HPF2, HPF4, DECIM. COLOR (dark to bright), PEAK, ATTACK, RELEASE.
- **USER:** the factory one is Nano. NOTE C-1 to C5; WAVE (2x saw, square or tri, the mixes, 3 rings); DETUNE
  -36 to 36; BALANCE; FILTER LP, HP, BP, BR; CUTOFF; KEYTRACK; RESON; EG TYPE D, A1D, A2D; EG TIME; PITCH EG;
  CUT EG; LFO TYPE (tri, saw, square, trap, peak, S&H, random); LFO FREQ (0.05 to 20 Hz); PITCH LFO; CUT LFO;
  AMP TYPE SR, ASR, DSR, DR; AMP TIME; GAIN; DRIVE soft, diode, hard, crush, shred; GLIDE; PHASE free or reset.

**Measured, 30 Dec 2026:** MULTI is silent if the note is let go after 50 ms. It needs 0.1 s to speak and up to
0.25 s to reach full, so we hold it 0.25 s.

## Effects
**Delay:** off, Stereo, Mono, Tape, and each again BPM-synced (TIME then reads 1/64 to 1). Units can add more.
- All: TIME, FB. Mix: LEVEL, RETURN pre or post the master effect, REVERB (delay into reverb).
- Stereo: SPREAD, FILTER off/LP/HP, CUTOFF, SAT, ROUTE normal/crossed/ping-pong.
- Mono: FILTER, CUTOFF, SAT. Tape: MOD, TRACKING, TONE, SAT, ROUTE.

**Reverb:** off, Room, Hall, Space, Riser (octave up), Submarine (octave down). TIME, INPUT, BRIGHT; RISE (Riser) or
DIVE (Submarine). Mix: LEVEL, RETURN pre or post.

**Master:** off or one of:
- Compressor: THRESH -64 to 0 dB, ATTACK 0.5 to 100 ms, RELEASE 50 ms to 1 s, RATIO 1 to 10, MAKEUP and KNEE 0 to
  8 dB, SIDECH off/on, WET 0-100%.
- Filter: MODE thru, LPF2, LPF4, BPF2, BPF4, HPF2, HPF4; SATURATE; RESON; CUTOFF.
- Boost: CENTER, WIDTH, SATURATE, BOOST 0 to 12 dB.
- EQ Three: LOW, MID, HIGH -64 to 6 dB; GAIN -6 to 6 dB; LOW/MID and MID/HIGH crossovers; SLOPE 12 or 24 dB.

## Sequencer (its own; we play it ourselves instead)
- 64 steps, 11 parts. Rate 8th, 16th, 32nd; triplet; length 1 to 64; per part too.
- Groove (SHIFT and TIME): swing 8 or 16, const offset, many hand-percussion, finger, lo-fi and other feels;
  VELO and TIME -100 to 100%.
- Per step: probability, alternate (play on some cycles), offset -50 to 49%, accent 1 to 127, ratchet 2 to 4 with
  flat, fall, rise or random, and motion for any setting.
- Chain up to 16 programs. Loop mode repeats held steps, forward or random, 1/4 to 4x speed.

## SHIFT and a button
1 audio in (level -48 to 6 dB; to none, delay, reverb, master, sidechain or output). 2 choke (group off or 1 to 4,
priority low, mid, high: so CH can cut OH). 3 random part sound. 4 reset part sound. 5 reset all sounds. 6 motion
on/off. 7 to 9 clear motion. 10 sync a part to step 1. 11 parts loop independently. 12 copy part. 13 random part
pattern. 14 clear part pattern. 15 clear all patterns. 16 **INIT program and kit**. Pressing the same one again undoes.

## GLOBAL settings
| Button | Page | Settings |
|---|---|---|
| 1 | Operations | QUEUE bar or sequence; **SAVE KIT with program** off/on (on overwrites the kit); TEMPO from program or locked; record quantise |
| 2 | UI | show values all or normal; knobs JUMP or CATCH; expand blank or copy |
| 3 | Metronome | off, click, bleep; always or recording; main and phones, or phones |
| 4, 5 | Individual outs | which part on each of OUT 1 to 4; whether it also leaves the main out |
| 7 | MIDI routing | CH 1 to 16, or a run such as 1-12; ROUTE USB+MIDI or USB |
| 8 | MIDI RX | program change, CC, transport: off/on |
| 9 | MIDI TX | the same, sent. CC on means turning a knob sends it |
| 10, 11 | Sync in, out | 8th or 16th; rise or fall |
| 12 | Clock | auto, internal, USB, MIDI |
| 14 | Hardware | brightness; auto power off (on by default, after 4 hours) |

## Files and samples
- USB drive mode shows Kits, Programs, Samples, Units.
- Samples: `001_name.wav` to `128_name.wav`; letters, digits and `-_!#$%&'()+.,;=@`. **The machine deletes files
  that don't follow the rule.** Native 48 kHz 32-bit float; others are converted at start, which is slower.
- Expansion bank: a folder `Samples/Expansion`.

## What the manual doesn't say
- Which channel it takes program change on in 1-12 mode. **Measured, 30 Dec 2026:** it took it on 1, 2 and 12.
  We send on 1.
- The range of any CC value, or what MIDI CC can't reach (compare the tables above with `map.json`: no sample
  choice, no cutoff, resonance, redux or drive on the sample parts, no effect choice).
- The layout of kit and program files.
