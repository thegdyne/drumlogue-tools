# Kit and program files: what is known

Read only, from a backup made on 30 Dec 2026. **Nothing has been written back.**

## Both kinds
- **The last 4 bytes are a CRC-32** (the zlib one, little-endian) of everything before them. Matches all 131 files
  in the backup, 66 kits and 65 programs.
- A kit is 592 bytes, `DLOGKIT`, its name at byte 0x14; the u32 at 0x0c is 572, the length from 0x10 to the checksum.
- A program is 17089 bytes, `DLOGPRG`. Its inside has not been looked at.

## The six sample parts of a kit
16-bit little-endian, signed. Each part has a block of 42 bytes. L is where its mixer level is:

| CH | OH | RS | CP | SP1 | SP2 |
|---|---|---|---|---|---|
| 0x0d4 | 0x0fe | 0x128 | 0x152 | 0x17c | 0x1a6 |

| From L | Holds | Values in factory kits | How sure |
|---|---|---|---|
| -28 | sample bank: CH, OH, RS, CP, MISC as 0 to 4 | 0 to 4 | Sure |
| -26 | sample, counted from 0 | 0 to 62 | Sure |
| -24 | tune, quarter semitones | -96 to 96 | Sure |
| -22 | decay (RS: its DECAY, 0 to 200) | 0 to 1023 | Likely |
| -20 | attack (SP: 0 to 1023; others 0 to 200) | 0 to 1023 | By the manual's order |
| -18 | start, halves of a percent | 0 to 57 | By the manual's order |
| -16 | end, the same | 200 usually | By the manual's order |
| -14 | cutoff: below 0 low-pass, above high-pass | -116 to 171 | Likely |
| -12 | resonance | 0 to 189 | By the manual's order |
| -10 | redux | 0 to 189 | By the manual's order |
| -8 | drive | 0 to 200 | Likely |
| -4, -2 | pan, spread | -88 to 100 | By the manual's order |
| 0 | level | 0 to 1023 | Sure |
| +2, +4 | delay send, reverb send | 0 to 200 | By the manual's order |
| +6 | master effect bypassed | 0 or 1 | Guess |
| +10, +12 | choke group, choke priority | 0 to 2 | Guess |

## How it was checked, against `kits.json`
- **Sample:** two kits with the same bank and sample, otherwise plain, differ in brightness by 0.04 octaves (middle
  of 244 pairs). Any two differ by 1.38.
- **Tune:** on the same sample, higher is brighter in 124 pairs and duller in 18.
- **Decay:** higher is longer in 50 pairs, shorter in 23. Many samples end before the decay does.
- **Drive:** brighter in 45, duller in 16. **Cutoff:** only 6 pairs to go on (4 up, 2 down).
- **Level:** C05 has 0 for OH and SP2, which recorded silent.

To settle the rest: save a kit twice with one knob moved, which needs his hands and his yes, and compare.

## The closed hat, on some kits
| Kit | Sample | Tune | Decay | Cutoff | Drive | Level |
|---|---|---|---|---|---|---|
| D13 | CH 7 | 0 | 459 | 0 | 0 | 1023 |
| A01 | CH 3 | 0 | 1023 | 0 | 0 | 518 |
| B11 | CH 2 | +1 | 1023 | 0 | 0 | 763 |
| B15 | CH 9 | +2 | 1023 | 71 | 21 | 592 |

(Sample as the screen would count it, from 1. Tune in semitones.) The analogue parts and MULTI are not mapped yet,
beyond the level of BD, SD, LT and HT at 0x040, 0x066, 0x088 and 0x0aa.
