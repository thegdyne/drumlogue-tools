"""Sets the drumlogue up from a track's DNA: which kit, which part plays each drum, and where the knobs go.

usage: <python with numpy, scipy> tools/outfit.py --sounds <recordings> --kits <backup>/Kits --out <beats.json>
           <number>=<file from every_drum.py>...

--sounds is the folder `hear.py` filled: kits/<program>/<part>-<velocity>.wav, every part of every kit, recorded from
the machine itself. --kits is a backup of its kit files, which say where each kit's knobs are. Both are only read.

Each drum of the record is compared with every part of every kit, by its sound in 40 bands over the first quarter
second. The analogue snare has little of the fizz most records have, so a snare can be two parts struck together: the
analogue drum and the sample that best adds what it lacks. No kit is a default: each track gets its own nearest three.
The out file is a beat file the player reads, with the three set-ups of each beat in it.
"""
import argparse
import itertools
import json
import struct
import sys
import wave
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import every_drum
import fine

RATE = every_drum.RATE
MID = np.sqrt(every_drum.TONES[1:] * every_drum.TONES[:-1])
SAMPLES = {"CH": 0x0d4, "OH": 0x0fe, "RS": 0x128, "CP": 0x152, "SP1": 0x17c, "SP2": 0x1a6}   # where a kit file has each level
LEVEL = {"BD": 0x040, "SD": 0x066, **SAMPLES}
HEARD = {"kick": (35, 700), "snare": (150, 16000), "snare 2": (150, 16000), "rim": (300, 16000), "hat": (2500, 18000),
         "open hat": (2500, 18000)}
MAY = {"snare": ("CP", "RS", "SP1", "SP2", "CH", "OH"), "snare 2": ("CP", "RS", "SP1", "SP2", "CH", "OH"),
       "rim": ("RS", "CP", "SP1", "SP2"), "hat": ("CH", "OH", "SP1", "SP2"), "open hat": ("OH", "CH", "SP1", "SP2")}
COUNTS = {"kick": 1.0, "snare": 1.5, "snare 2": 0.7, "rim": 0.3, "hat": 1.0, "open hat": 0.5}      # how much each matters
KICK = -20.0                # dB: every beat's kick is this loud on the machine, so changing beat loses no weight
TOP = 118                   # the velocity a loud hit is played at, which leaves room to lean on it
LONG, LONGER = 100, 1.5     # ms, and times its usual length: from here a hat counts as open
FEWEST = 10
# Measured on the machine, one knob at a time, on D13's kick
KICK_LENGTH = ((0, 39), (32, 63), (47, 99), (64, 177), (96, 300), (127, 453))         # decay, ms to fall 20 dB
KICK_CLICK = ((32, 1.27), (64, 1.69), (96, 2.12), (127, 2.35))                         # attack, brightness over pitch
KICK_TUNE, KICK_SWEEP, SNARE_TUNE = 0.66 / 127, 1.5 / 127, 0.59 / 127                  # octaves for each step


def db(a):
    return 10 * np.log10(np.maximum(a, 1e-12))


def read(file):
    with wave.open(str(file)) as w:
        rate, wide, channels = w.getframerate(), w.getsampwidth(), w.getnchannels()
        raw = np.frombuffer(w.readframes(w.getnframes()), "u1").reshape(-1, channels, wide)[:, 0]
    full = np.zeros((len(raw), 4), "u1")
    full[:, 4 - wide:] = raw
    y = full.view("<i4")[:, 0] / 2 ** 31
    g = np.gcd(rate, RATE)
    return np.concatenate([np.zeros(RATE // 10), resample_poly(y - np.median(y), RATE // g, rate // g), np.zeros(RATE)])


def tone(y, at, lo, hi):
    """The strongest pitch between lo and hi, and how much of everything it is the strongest of."""
    seg = y[at + 350:at + 5300]
    p = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 17)) ** 2
    hz = np.fft.rfftfreq(1 << 17, 1 / RATE)
    inside = (hz > lo) & (hz < hi)
    i = int(np.argmax(p[inside]))
    return float(hz[inside][i]), float(p[inside][i] / p[hz > 35].max())


def machine(sounds, kits):
    """Every kit: what each part sounds like, how loud at three velocities, and where its knobs are."""
    out = {}
    for file in sorted(kits.glob("*.drmlgkit")):
        name, raw = file.name[:3], file.read_bytes()
        at = lambda offset: struct.unpack_from("<h", raw, offset)[0]
        if not (sounds / "kits" / name).is_dir():
            continue
        parts = {}
        for part in LEVEL:
            loud, full = [], None
            for v in (30, 80, 127):
                wav = sounds / "kits" / name / f"{part}-{v}.wav"
                y = read(wav) if wav.exists() else np.zeros(RATE)
                if np.abs(y).max() < 1e-4:
                    break
                start = fine.onset(y, RATE, int(np.argmax(np.abs(y) > .05 * np.abs(y).max())))
                one = every_drum.describe(np.stack([y, y], 1), start, 1.0)
                loud.append(one["level_db"])
                if v == 127:
                    full = {**one, "hz": tone(y, start, 35, 140) if part == "BD" else tone(y, start, 130, 420)}
            if full and full["level_db"] > -62 and at(LEVEL[part]) > 0:
                parts[part] = {"loud": loud, "sound": np.array(full["sound"]), "length": full["length_ms"], "hz": full["hz"],
                               "level": at(LEVEL[part]) / 1023 * 127}
                if part in SAMPLES:
                    span = 200 if part == "RS" else 1023
                    parts[part].update(decay=at(SAMPLES[part] - 22) / span * 127, choke=at(SAMPLES[part] + 10))
        if {"BD", "SD"} <= set(parts):
            parts["BD"].update(tune=at(0x2a) / 1023 * 127, sweep=at(0x38) / 200 * 127, decay=at(0x2e) / 1023 * 127)
            parts["SD"].update(tune=at(0x54) / 1023 * 127, snap=at(0x52) / 1023 * 127, decay=at(0x58) / 1023 * 127)
            out[name] = {"name": file.name[4:].replace("_Kit.drmlgkit", "").replace("_", " "), "parts": parts}
    return out


# ---- The record
def lanes(track):
    """The record's drums, each a list of hits. A hat that rings on is an open one, whatever kind it was put in."""
    hits = [h for h in track["hits"] if h["drum"] and h["bar"] >= 0 and abs(h["late"]) < .25]   # between steps: not the beat's
    usual = np.median([h["length_ms"] for h in hits if h["drum"] == "closed hat"] or [0])
    out = {}
    for h in hits:
        lane = {"clap": "snare 2", "second snare": "snare 2", "closed hat": "hat"}.get(h["drum"], h["drum"])
        if lane == "hat" and h["length_ms"] >= LONG and h["length_ms"] >= LONGER * usual:
            lane = "open hat"
        if lane in HEARD:
            out.setdefault(lane, []).append(h)
    return {lane: some for lane, some in out.items() if len(some) >= FEWEST}


def wanted(record):
    """What each drum of the record sounds like: the middle of its loud, uncovered hits."""
    at = lambda lane: {(h["bar"], h["step"]) for h in record.get(lane, [])}
    cover = at("kick") | at("snare") | at("snare 2")
    out = {}
    for lane, hits in record.items():
        loud = np.percentile([h["level_db"] for h in hits], 60)
        some = [h for h in hits if h["level_db"] >= loud]
        if lane in ("hat", "open hat", "rim"):
            some = [h for h in some if (h["bar"], h["step"]) not in cover] or some
        mid = lambda key, all_=some: float(np.median([h[key] for h in all_]))
        # its body: the pitch most of its hits share, where it has one
        low, high = (35, 140) if lane == "kick" else (140, 350)
        tones = [h["pitch_hz"] for h in hits if h["pitch_hz"] and low < h["pitch_hz"] < high]
        out[lane] = {"sound": np.median([h["sound"] for h in some], 0), "length": mid("length_ms"),
                     "bright": mid("bright_hz"), "db": mid("level_db"),
                     "hz": float(np.median(tones)) if len(tones) >= max(5, len(hits) * .05) else None}
    return out


# ---- Putting one on the other
def shape(sound, lane):
    lo, hi = HEARD[lane]
    s = np.asarray(sound)[:, (MID >= lo) & (MID <= hi)]
    return np.maximum(s - s.max(), -36)


def apart(a, b):
    """How unlike two sounds are, in dB. What is quiet in both counts for little."""
    weight = (np.maximum(a, b) + 36) / 36
    return float(np.sqrt((weight * (a - b) ** 2).sum() / max(weight.sum(), 1e-9)))


def loud_at(part, velocity):
    a, b, c = (part["loud"] + [part["loud"][-1]] * 3)[:3]
    return float(np.interp(velocity, (30, 80, 127), (a, b, c)))


def set_level(part, want):
    """(the level knob, dB short of it)"""
    knob = part["level"] * 10 ** ((want - loud_at(part, TOP)) / 40)
    return int(np.clip(round(knob), 1, 127)), max(0.0, 40 * np.log10(knob / 127))


def lengthen(part, want, long=30):
    """The decay knob of a sample part. How far a step of it goes is an estimate: about 30 for a doubling."""
    return int(np.clip(round(part["decay"] + long * np.log2(want / part["length"])), 4, 127))


def kick(part, want):
    off, knobs = 0.0, []
    octaves = np.log2(want["hz"] / part["hz"][0]) if want["hz"] else 0.0
    tune = float(np.clip(part["tune"] + octaves / KICK_TUNE, 0, 127))
    left = octaves - (tune - part["tune"]) * KICK_TUNE
    sweep = float(np.clip(part["sweep"] + left / KICK_SWEEP, max(0, part["sweep"] - 40), min(127, part["sweep"] + 40)))
    left -= (sweep - part["sweep"]) * KICK_SWEEP
    knobs += [("tune", tune), ("sweep", sweep)]
    off += abs(left) * 12 + abs(octaves) * 1.5
    steps, ms = zip(*KICK_LENGTH)
    want_ms = np.log2(want["length"] / part["length"]) + np.interp(part["decay"], steps, np.log2(ms))
    decay = float(np.interp(want_ms, np.log2(ms), steps))
    off += abs(want_ms - np.interp(decay, steps, np.log2(ms))) * 6
    knobs += [("decay", decay)]
    steps, ratio = zip(*KICK_CLICK)
    if want["hz"]:
        knobs += [("attack", float(np.interp(want["bright"] / want["hz"], ratio, steps)))]
    return off + apart(shape(want["sound"], "kick"), shape(part["sound"], "kick")) * .5, knobs


def snare(parts, want, lane, extra):
    """(how far off, dB the analogue drum and the extra part are under the whole). extra is a part, or None."""
    target, body = shape(want["sound"], lane), np.asarray(parts["SD"]["sound"]) - np.max(parts["SD"]["sound"])
    if extra is None:
        return apart(target, shape(body, lane)), 0.0, None
    fizz = np.asarray(parts[extra]["sound"]) - np.max(parts[extra]["sound"])
    best = None
    for gap in range(-18, 19, 3):                   # the extra part this much over or under the drum
        both = db(10 ** (body / 10) + 10 ** ((fizz + gap) / 10))
        far = apart(target, shape(both, lane))
        if best is None or far < best[0]:
            best = far, gap
    far, gap = best
    part_db = lambda s, g: db(np.sum(10 ** ((np.asarray(s)[:2] + g) / 10)))
    b, f = part_db(body, 0), part_db(fizz, gap)
    whole = db(10 ** (b / 10) + 10 ** (f / 10))
    return far, float(b - whole), float(f - whole)


def outfits(kit, want):
    """The best way to play these drums on one kit: (how far off, its plan)."""
    parts = kit["parts"]
    lowest = want["kick"]["db"]
    goal = {lane: KICK + w["db"] - lowest for lane, w in want.items()}
    off, turned = kick(parts["BD"], want["kick"])
    level, short = set_level(parts["BD"], KICK)
    off += short * 1.5
    knobs = [["BD", k, int(round(v))] for k, v in turned] + [["BD", "level", level]]
    others = [lane for lane in ("snare", "snare 2", "hat", "open hat", "rim") if lane in want]
    choices = []
    for lane in others:
        some = []
        for part in MAY[lane]:
            if part not in parts:
                continue
            if lane.startswith("snare"):
                far, under, fizz = snare(parts, want[lane], lane, part)
                lost = max(set_level(parts["SD"], goal[lane] + under)[1], set_level(parts[part], goal[lane] + fizz)[1])
            else:
                far = apart(shape(want[lane]["sound"], lane), shape(parts[part]["sound"], lane))
                lost = set_level(parts[part], goal[lane])[1]
                far += 3 * max(0.0, np.log2(want[lane]["length"] / parts[part]["length"]))     # none can be made longer
            some.append((COUNTS[lane] * (far + lost), part))
        if lane.startswith("snare"):
            far, under, _ = snare(parts, want[lane], lane, None)
            some.append((COUNTS[lane] * (far + set_level(parts["SD"], goal[lane])[1]), None))
        choices.append(some)
    best = None
    for pick in itertools.product(*choices):
        used = [p for _, p in pick if p]
        if len(set(used)) < len(used):
            continue
        total = sum(c for c, _ in pick)
        groups = {lane: parts[p].get("choke", 0) for lane, (_, p) in zip(others, pick) if p}
        for a, b in itertools.combinations(groups, 2):       # one would cut the other off, unless they are the two hats
            total += 2.0 if groups[a] and groups[a] == groups[b] and {a, b} != {"hat", "open hat"} else 0
        if best is None or total < best[0]:
            best = total, pick
    if best is None:
        return None
    plays, curves = {"kick": [["BD", 0]]}, {}
    for lane, (_, part) in zip(others, best[1]):
        if lane.startswith("snare"):
            _, under, fizz = snare(parts, want[lane], lane, part)
            plays[lane] = [["SD", under]] + ([[part, fizz]] if part else [])
        else:
            plays[lane] = [[part, 0]]
    sd = parts["SD"]
    main = want["snare"] if "snare" in want else want.get("snare 2")
    if main:
        octaves = np.log2(main["hz"] / sd["hz"][0]) if main["hz"] and sd["hz"][1] > .9 else 0
        longer = np.log2(main["length"] / sd["length"]) / 2.6 * 127
        knobs += [["SD", "tune", int(np.clip(round(sd["tune"] + octaves / SNARE_TUNE), 0, 127))], ["SD", "snappy_level", 127],
                  ["SD", "snappy_decay", int(np.clip(round(sd["snap"] + longer), 8, 127))],
                  ["SD", "decay", int(np.clip(round(sd["decay"] + longer), 0, 127))]]
    level_of, short_of = {}, {}
    loudest = lambda lane: -(goal[lane] + (plays[lane][0][1] or 0))         # of two snares, the one that needs more of the drum
    for lane in ["kick"] + sorted((l for l in plays if l != "kick"), key=loudest):
        struck = plays[lane]
        for i, (part, under) in enumerate(struck):
            if lane == "kick":
                continue
            want_db = goal[lane] + (under or 0)
            if part == "SD" and "SD" in level_of:             # both snares share it: the quieter one is struck softer
                struck[i][1] = round(want_db - level_of["SD"], 1)
                continue
            knob, lost = set_level(parts[part], want_db)
            knobs.append([part, "level", knob])
            level_of[part], short_of[lane] = want_db - lost, round(max(short_of.get(lane, 0), lost), 1)
            struck[i][1] = 0
            if part in SAMPLES:
                knobs.append([part, "decay", lengthen(parts[part], want[lane]["length"])])
    for part in {p for struck in plays.values() for p, _ in struck}:
        curves[part] = [round(v, 1) for v in (parts[part]["loud"] * 3)[:3]]
    return off + best[0], {"name": kit["name"], "plays": plays, "knobs": knobs, "loud": curves, "short_db": short_of,
                           "off": {lane: round(c, 1) for lane, (c, _) in zip(others, best[1])}}


def beat(record, bpm):
    """The hits as the player takes them: [place, late, level, how long against its usual]. Places count from 1."""
    clean = {}
    for lane, hits in record.items():
        top = np.percentile([h["level_db"] for h in hits], 90)
        usual = np.median([h["length_ms"] for h in hits])
        seen = {}
        for h in hits:
            at = h["bar"] * 16 + h["step"]
            level = int(np.clip(round(TOP * 10 ** ((h["level_db"] - top) / 40)), 1, 127))
            late = h["late"] if abs(h["late"]) >= .08 else 0.0          # what is under 10 ms wanders with the record itself
            long = 1.0 if h["cut"] else float(np.clip(h["length_ms"] / usual, .4, 2.5))
            if at not in seen or level > seen[at][2]:
                seen[at] = [at, round(late, 3), level, round(long, 2)]
        clean[lane] = [seen[at] for at in sorted(seen)]
    return {"bpm": bpm, "bars": max(h[-1][0] for h in clean.values()) // 16 + 1, "clean": clean}


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("tracks", nargs="+", help="<number>=<file>")
    a.add_argument("--sounds", type=Path, required=True)
    a.add_argument("--kits", type=Path, required=True)
    a.add_argument("--out", type=Path, required=True)
    a = a.parse_args()
    all_kits = machine(a.sounds, a.kits)
    if not all_kits:
        sys.exit("No kits that are both recorded and backed up were found.")
    print(f"{len(all_kits)} kits", flush=True)
    beats = {}
    for pair in a.tracks:
        number, file = pair.split("=", 1)
        track = json.loads(Path(file).read_text())
        record = lanes(track)
        want = wanted(record)
        found = sorted(((far, name, plan) for name, kit in all_kits.items()
                        for far, plan in [outfits(kit, want) or (0, None)] if plan), key=lambda f: f[0])
        beats[number] = {**beat(record, track["bpm"]), "setups": [{"kit": name, **plan} for _, name, plan in found[:3]]}
        print(f"\nBeat {number}: {', '.join(f'{lane} {len(h)}' for lane, h in record.items())}")
        for far, name, plan in found[:3]:
            print(f"  {name} {plan['name']:14} {far:5.1f} off  " + "; ".join(
                f"{lane}: {'+'.join(p for p, _ in struck)}" for lane, struck in plan["plays"].items()), plan["short_db"], flush=True)
    a.out.write_text(json.dumps({"beats": beats}, separators=(",", ":")))
    print(f"\nSaved to {a.out}")


if __name__ == "__main__":
    main()
