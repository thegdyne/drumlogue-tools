"""Hears one or more tracks as they play, and writes down every hit of every drum. Saves numbers, never sound.

usage: <python with numpy, scipy, torch, demucs, mdxnet-infer> tools/every_drum.py --out <folder> <track folder>...
           [--audio <file>]   measure one recording instead of listening
           [--again]          place and name the hits already saved in --out, without hearing anything

Each track folder holds what is known of that track, as for capture.py: hits.json and curves.npz. They say where the
bars are. Give the folders in the order the tracks will play. They may run straight on from one another.

capture.py measures a few hits of kick, snare and hat. This finds all the drums: Demucs takes the drums out of the
record, then DrumSep splits them into six parts. A part is not yet a drum: a rim can come out with the toms, and an
open hat with the ride. So every hit is measured, like hits are put together, and each kind is named by its sound.

For each track it writes <name>.json, with every hit, and <name>-curves.npz, with the loudness of each part every
1 ms in 8 bands, so that hits can be looked for and named again without hearing the track again.
"""
import argparse
import json
import sys
import time
import traceback
import types
from pathlib import Path

import numpy as np
from scipy.signal import butter, find_peaks, resample_poly, sosfiltfilt

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import capture
import fine

RATE = 44100
HOP = 44                                   # about 1 ms, as in the saved curves
PARTS = ("kick", "snare", "toms", "hh", "ride", "crash")
METAL = ("hh", "ride", "crash")
BANDS = ((35, 110), (110, 300), (300, 900), (900, 2500), (2500, 5000), (5000, 9000), (9000, 14000), (14000, 20000))
TONES = np.geomspace(35, 18000, 41)        # edges of the 40 bands each hit's sound is kept in
WINDOWS = ((0, .012), (.012, .05), (.05, .12), (.12, .25))     # seconds after the hit
OWN = 0.35                                 # a hit belongs to a part that holds this share of it, or more
UNDER = 26                                 # dB below a part's loud hits that still counts
APART = 0.045                              # seconds between two hits of one part
TOGETHER = 7.0                             # dB: how unlike two hits can be and still be the same kind
FEWEST = 6                                 # a kind with fewer hits than this is left unnamed


def splitter():
    """DrumSep, ready to use. Its files are fetched once and checked. See THIRD-PARTY.md for their terms."""
    import torch
    sys.modules.setdefault("librosa", types.ModuleType("librosa"))   # it only resamples, and is given RATE already
    from mdxnet_infer.inference import MDX23CInference

    def ready(device):
        return MDX23CInference.from_pretrained("drumsep-6stem", device=device, progress=False)

    engine = [ready("mps" if torch.backends.mps.is_available() else "cpu")]

    def split(drums):
        sound = drums.astype("float32")
        try:
            out = engine[0].separate(sound, sample_rate=RATE, overlap=2, progress=False)
        except (RuntimeError, NotImplementedError) as e:
            if engine[0].device.type == "cpu":
                raise
            print(f"The graphics chip can't do this ({str(e)[:80]}). Using the processor: slower.", flush=True)
            engine[0] = ready("cpu")
            out = engine[0].separate(sound, sample_rate=RATE, overlap=2, progress=False)
        if not all(np.isfinite(out[name]).all() for name in PARTS):
            raise RuntimeError("the drum splitter gave nonsense")
        return {name: out[name][:len(drums)].astype(float) for name in PARTS}

    return split


def powers(mono):
    """Mean power each 1 ms in each band."""
    n = len(mono) // HOP
    out = []
    for lo, hi in BANDS:
        y = sosfiltfilt(butter(3, [lo, hi], "bandpass", fs=RATE, output="sos"), mono) ** 2
        out.append(y[:n * HOP].reshape(n, HOP).mean(1))
    return np.array(out)


def spectrum(mono, at, window):
    a, z = at + int(window[0] * RATE), at + int(window[1] * RATE)
    seg = mono[a:z]
    if len(seg) < 64:
        return np.full(len(TONES) - 1, 1e-12)
    size = 1 << 14
    p = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), size)) ** 2 / len(seg) ** 2
    hz = np.fft.rfftfreq(size, 1 / RATE)
    return np.array([p[(hz >= lo) & (hz < hi)].sum() for lo, hi in zip(TONES, TONES[1:])]) + 1e-12


def find(part, drums):
    """The times, in ms, at which this part has a hit of its own. Both are powers()."""
    quick = np.array([np.convolve(b, np.ones(4) / 4, "same") for b in part])
    level = 10 * np.log10(quick + 1e-12)
    rise = np.zeros_like(level)
    rise[:, 8:] = level[:, 8:] - level[:, :-8]
    top = np.percentile(level, 99.8, axis=1)
    loudest = top.max()
    good = (level > loudest - UNDER - 12) & (level > top[:, None] - UNDER)
    jump = np.where(good, np.clip(rise, 0, 30), 0).max(0)
    peaks, _ = find_peaks(jump, height=7, distance=int(APART * 1000))
    found = []
    for p in peaks:
        a, z = max(0, p - 4), p + 30
        mine, whole = part[:, a:z].mean(1), drums[:, a:z].mean(1)
        main = int(np.argmax(mine))
        if 10 * np.log10(mine.sum() + 1e-12) < loudest - UNDER - 6:
            continue
        if mine[main] < OWN * whole[main]:           # mostly some other part's: what the splitting left behind
            continue
        before, after = part[main, max(0, p - 18):max(1, p - 6)].mean(), part[main, p:p + 12].mean()
        if after < 2.5 * before:                     # a flutter in the tail of the hit before, not a new one
            continue
        found.append(int(p))
    return found


def describe(sound, at, room):
    """One hit, in numbers. `room` is the seconds until this part's next hit."""
    mono = sound.mean(1)
    shape = np.array([spectrum(mono, at, w) for w in WINDOWS])
    first = shape[0] * .25 + shape[1] * .75
    mid = np.sqrt(TONES[1:] * TONES[:-1])
    seg = mono[at:at + int(min(room, 1.0) * RATE)] ** 2
    n = max(1, len(seg) // (HOP * 3))
    env = 10 * np.log10(seg[:n * HOP * 3].reshape(n, -1).mean(1) + 1e-12)
    peak = int(np.argmax(env[:20]))
    under = np.flatnonzero(env[peak:] < env[peak] - 20)
    top = int(np.argmax(first))
    tone = mono[at + int(.008 * RATE):at + int(min(room, .12) * RATE)]
    pitch = tonal = None
    if len(tone) > 900:
        size = 1 << 17
        p = np.abs(np.fft.rfft(tone * np.hanning(len(tone)), size)) ** 2
        f = np.fft.rfftfreq(size, 1 / RATE)
        low = (f > 35) & (f < 4000)
        pitch = float(f[low][int(np.argmax(p[low]))])
        near = (f > pitch * .9) & (f < pitch * 1.1)
        tonal = float(p[near].sum() / (p[f > 35].sum() + 1e-12))
    early = sound[at:at + int(.05 * RATE)]
    left, right = (early ** 2).mean(0) + 1e-12
    steps = mono[at:at + int(.045 * RATE)] ** 2
    m = len(steps) // (HOP * 2)
    fast = 10 * np.log10(steps[:m * HOP * 2].reshape(m, -1).mean(1) + 1e-12)
    bursts = len(find_peaks(np.pad(fast, 1, constant_values=-120), prominence=5, height=fast.max() - 9)[0])
    return {"level_db": round(float(10 * np.log10((early.mean(1) ** 2).mean() + 1e-12)), 1),
            "length_ms": int((peak + (under[0] if len(under) else len(env) - peak)) * 3),
            "cut": not len(under),
            "pitch_hz": None if pitch is None else round(pitch, 1),
            "tonal": None if tonal is None else round(tonal, 2),
            "strongest_hz": round(float(mid[top])),
            "bright_hz": round(float(np.exp((first * np.log(mid)).sum() / first.sum()))),
            "bursts": bursts,
            "left_right": round(float((right - left) / (right + left)), 2),
            "sound": [[round(float(v), 1) for v in 10 * np.log10(w)] for w in shape]}


def kinds(hits):
    """Puts like hits together by their tone and length. Returns a number for each hit, commonest kind first."""
    if not hits:
        return []
    look = []
    for h in hits:
        s = np.array(h["sound"])[:3]
        s = np.maximum(s - s.max(), -36)
        look.append(np.concatenate([s.ravel() / np.sqrt(s.size), [2.5 * np.log2(max(h["length_ms"], 12) / 12)]]))
    look = np.array(look)
    far = lambda m: np.linalg.norm(look[:, None] - np.array(m)[None], axis=2)
    middles = [look[0]]
    for _ in range(12):
        for v in look:
            if len(middles) < 12 and min(np.linalg.norm(v - m) for m in middles) > TOGETHER:
                middles.append(v)
        label = far(middles).argmin(1)
        merged = []
        for k in np.argsort([-(label == k).sum() for k in range(len(middles))]):
            if (label == k).any():
                m = np.median(look[label == k], 0)
                if all(np.linalg.norm(m - o) > TOGETHER * .7 for o in merged):
                    merged.append(m)
        if len(merged) == len(middles) and np.allclose(merged, middles):
            break
        middles = merged
    label = far(middles).argmin(1)
    order = sorted(set(label.tolist()), key=lambda k: -(label == k).sum())
    return [order.index(k) for k in label]


def name(part, hits, main, steady):
    """What a kind of hit is, from how it sounds. None when it can't be told.

    main: it is the loudest of the common kinds in its part. steady: it lands on the steps and comes round again,
    which what the splitting leaves behind doesn't."""
    def mid(key):
        return float(np.median([h[key] for h in hits if h[key] is not None] or [0]))
    long, bright, hz, tonal = mid("length_ms"), mid("bright_hz"), mid("strongest_hz"), mid("tonal")
    if not steady:
        return None
    if part in METAL + ("metal",):
        return "crash" if long > 450 else "open hat" if long > 100 else "closed hat" if bright > 4500 else None
    if part == "kick":
        return "kick"
    if part == "snare":                       # the main one is the snare, however short or bright the record has it
        return "snare" if main else "rim" if long < 60 else "clap" if hz > 600 and tonal < .3 else "second snare"
    if long < 60 and hz > 350:
        return "rim"
    return "kick" if hz < 80 else "tom" if hz < 450 and tonal > .3 else None


def pulse(hits, bpm):
    """A function from seconds to steps, which follows the track's own time. Records drift, so no fixed tempo fits."""
    step = 60 / bpm / 4
    loud = {p: max((h["level_db"] for h in hits if h["part"] == p), default=0) for p in {h["part"] for h in hits}}
    use = [h for h in hits if h["level_db"] > loud[h["part"]] - 20]
    t = np.array([h["time"] for h in use])
    weight = np.array([3.0 if h["part"] in ("kick", "snare") else 1.0 for h in use])
    every, phase = np.arange(0, t.max() + 2), []
    for at in every:
        near = np.abs(t - at) < 5
        z = (weight[near] * np.exp(2j * np.pi * t[near] / step)).sum() / max(weight[near].sum(), 1e-9)
        phase.append(np.angle(z) if near.sum() >= 8 and abs(z) > .5 else np.nan)
    phase = np.array(phase)
    known = ~np.isnan(phase)
    if known.sum() < 5:
        raise ValueError("no steady beat was found in it")
    path = np.interp(every, every[known], np.unwrap(phase[known])) / (2 * np.pi)
    return lambda s: s / step - float(np.interp(s, every, path))


def placed(hits, bpm):
    """Gives each hit its bar, step and lateness. Each hit comes with the bar and step the first capture would give
    it: most of those agree on which step is the first. Where they don't, the snare's own place, 5 and 13, decides."""
    steps = pulse(hits, bpm)
    at = [steps(h["time"]) for h in hits]
    votes = {}
    for s, h in zip(at, hits):
        if h["bar"] is not None and h["part"] in ("kick", "snare"):
            v = round(s - (h["bar"] * 16 + h["step"] - 1))
            votes[v] = votes.get(v, 0) + 1
    most = max(votes.values())
    top = max(h["level_db"] for h in hits if h["part"] == "snare") if any(h["part"] == "snare" for h in hits) else 0
    backbeat = lambda v: sum(round(s - v) % 16 in (4, 12) for s, h in zip(at, hits)
                             if h["part"] == "snare" and h["level_db"] > top - 12)
    first = max((v for v in votes if votes[v] > most * .2), key=lambda v: (backbeat(v), votes[v]))
    for s, h in zip(at, hits):
        whole = round(s - first)
        h["bar"], h["step"], h["late"] = whole // 16, whole % 16 + 1, round(s - first - whole, 3)


def named(hits):
    """Names every hit by its kind, and lists the kinds."""
    bars = len({h["bar"] for h in hits})
    of = {}
    for h in hits:
        of.setdefault(h["kind"], []).append(h)
    groups = []
    for kind, mine in sorted(of.items()):
        part = mine[0]["part"]
        level = lambda some: float(np.median([h["level_db"] for h in some]))
        common = [k for k in of.values() if k[0]["part"] == part and len(k) >= max(FEWEST, bars / 2)]
        main = bool(common) and max(common, key=level) is mine
        on = np.mean([abs(h["late"]) < .2 for h in mine])
        where = {(h["bar"], h["step"]) for h in mine}
        again = np.mean([(b - 2, s) in where or (b + 2, s) in where for b, s in where])
        luck = 1 - (1 - len(where) / bars / 16) ** 2
        steady = len(mine) >= FEWEST and on > .8 and (main or again > max(.14, 2 * luck) or again > .8)
        what = name(part, mine, main, steady)
        for h in mine:
            h["drum"] = what
        group = {"kind": kind, "drum": what, "hits": len(mine), "on the steps": round(float(on), 2),
                 "comes round again": round(float(again), 2)}
        for key in ("level_db", "length_ms", "pitch_hz", "tonal", "strongest_hz", "bright_hz", "left_right"):
            group[key] = round(float(np.median([h[key] for h in mine if h[key] is not None] or [0])), 2)
        groups.append(group)
    return groups


def listed(parts, place):
    """Every hit of every part, in kinds. place(seconds) is (bar, step, late) as the first capture has it, or None."""
    drums = powers(sum(parts.values()).mean(1))
    metal = sum(parts[p] for p in METAL)             # one hat can be shared out between these, so it is looked for in all
    hits = []
    for part, sound in [(p, s) for p, s in parts.items() if p not in METAL] + [("metal", metal)]:
        mono = sound.mean(1)
        found = find(powers(mono), drums)
        here = []
        for i, p in enumerate(found):
            at = fine.onset(mono, RATE, p * HOP, .012)
            room = (found[i + 1] - p) / 1000 if i + 1 < len(found) else 1.0
            if at + RATE // 4 >= len(sound):
                continue
            bar, step, late = place(at / RATE) or (None, None, None)
            here.append({"part": part, "time": round(at / RATE, 4), "bar": bar, "step": step, "late": late,
                         **describe(sound, at, room)})
        for h, k in zip(here, kinds(here)):
            h["kind"] = f"{part} {k + 1}"
        hits += here
    return sorted(hits, key=lambda h: h["time"])


def grid(saved, shift):
    """Where a moment of this hearing falls in the bars that are already known."""
    known = sorted((h["time"] + shift(h["time"]), h["bar"] * 16 + h["step"] - 1)
                   for lane in capture.LANES for h in saved["hits"][lane])
    times, steps = np.array([k[0] for k in known]), np.array([k[1] for k in known], float)
    one = 60 / saved["bpm"] / 4

    def place(t):
        i = int(np.searchsorted(times, t))
        near = slice(max(0, i - 12), i + 12)
        if np.abs(times[near] - t).min() > 30:
            return None
        zero = np.median(times[near] - steps[near] * one)        # many hits together: one early hit moves nothing
        s = (t - zero) / one
        whole = int(round(s))
        return whole // 16, whole % 16 + 1, round(float(s - whole), 3)

    return place


def small(parts):
    """Loudness of each part as the saved curves have it: the change from one ms to the next, in hundredths of dB."""
    out = {}
    for part, sound in parts.items():
        for (lo, hi), p in zip(BANDS, powers(sound.mean(1))):
            level = np.round(1000 * np.log10(p + 1e-9)).astype("int32")
            out[f"{part} {lo}-{hi}"] = np.diff(level, prepend=0).astype("int16")
    return out


def length_of(folder):
    with np.load(folder / "curves.npz") as z:
        return len(z["drums 110-5000"]) * capture.CURVE_HOP / capture.CURVE_RATE


def one_track(folder, x, rate, split, out):
    """Measures one track out of what was heard. Returns the seconds into x at which it starts."""
    saved = json.loads((folder / "hits.json").read_text())
    with np.load(folder / "curves.npz") as z:
        curves = {f"drums {lo}-{hi}": z[f"drums {lo}-{hi}"] for lo, hi in capture.BANDS}
    began = time.time()
    drums = capture.separate(x.astype(float), rate)["drums"]
    times, shifts, agree = capture.line_up(capture.loudness_of(drums, rate), capture.saved_loudness(curves))
    if agree < 0.7:
        raise ValueError(f"it doesn't look like the track that was captured before (agreement {agree:.2f})")
    if rate != RATE:
        drums = resample_poly(drums, RATE // np.gcd(rate, RATE), rate // np.gcd(rate, RATE), axis=0)
    start = float(np.interp(0, times, shifts))
    first = max(0, int((start - .5) * RATE))
    drums = drums[first:int((start + length_of(folder) + 1) * RATE)]                       # this track and no other
    parts = split(drums)
    hits = listed(parts, grid(saved, lambda t: float(np.interp(t, times, shifts)) - first / RATE))
    out.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(out / f"{folder.name}-curves.npz", **small(parts))
    write(out / f"{folder.name}.json", {"bpm": saved["bpm"], "agreement": round(agree, 3),
                                        "tones_hz": [round(float(v)) for v in TONES], "windows_s": WINDOWS,
                                        "hits": hits})
    print(f"Done in {time.time() - began:.0f} s", flush=True)
    return start


def write(file, track):
    """Places and names the hits, and saves them."""
    placed(track["hits"], track["bpm"])
    groups = track["kinds"] = named(track["hits"])
    file.write_text(json.dumps(track))
    print(f"\n{file.stem}", flush=True)
    for g in sorted(groups, key=lambda g: -g["hits"]):
        if g["hits"] >= FEWEST:
            print(f"  {g['drum'] or 'not sure':11}{g['hits']:5} hits   {g['kind']:9}{g['length_ms']:5.0f} ms  "
                  f"{g['strongest_hz']:6.0f} Hz", flush=True)


def all_tracks(tracks, x, rate, split, out):
    """Each track out of one long hearing, in order. Returns the names of those that couldn't be done."""
    at, wrong = 0.0, []
    for folder in tracks:
        length = length_of(folder)
        a0, z0 = max(0, int((at - 3) * rate)), int((at + length + 45) * rate)
        try:
            if len(x) - a0 < (length - 5) * rate:
                raise ValueError("it wasn't heard to the end")
            at = a0 / rate + one_track(folder, x[a0:z0], rate, split, out) + length
        except Exception as e:                     # one track going wrong must not lose the others
            wrong.append(folder.name)
            print(f"\n{folder.name}: not saved, {e}", flush=True)
            if not isinstance(e, ValueError):
                traceback.print_exc()
            at += length
    return wrong


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("tracks", type=Path, nargs="+")
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--audio", type=Path, help="measure this recording instead of listening")
    a.add_argument("--settings", type=Path, default=HERE.parent / "settings.json")
    a.add_argument("--again", action="store_true", help="place and name the saved hits again")
    a = a.parse_args()
    if a.again:
        for t in a.tracks:
            file = a.out / f"{t.name}.json"
            write(file, json.loads(file.read_text()))
        return
    for t in a.tracks:
        if not (t / "hits.json").exists() or not (t / "curves.npz").exists():
            sys.exit(f"Nothing is saved for {t.name}.")
    if not a.audio and not a.settings.exists():
        sys.exit(f"There is no {a.settings.name}. Copy settings.example.json and fill it in.")
    lengths = sum(length_of(t) for t in a.tracks)
    print("Getting ready. Don't play anything yet.", flush=True)
    split = splitter()
    hiss = np.random.default_rng(1).normal(0, 1e-3, (RATE * 4, 2))
    split(hiss)                                    # both splitters are tried before anything has to be played
    capture.separate(hiss, RATE)
    if a.audio:
        x, rate = capture.read_audio(a.audio)
    else:
        settings = json.loads(a.settings.read_text())
        print(f"{len(a.tracks)} to play, about {lengths / 60:.0f} minutes.", flush=True)
        if len(a.tracks) > 1:
            capture.ENDED = 20.0                   # a gap between two tracks isn't the end
        x, rate = capture.listen([str(Path(settings["hear"][0]).expanduser()), *settings["hear"][1:]], lengths)
    print(f"Heard {len(x) / rate / 60:.1f} minutes. You can stop the music now. Measuring.", flush=True)
    wrong = all_tracks(a.tracks, x, rate, split, a.out)
    print(f"\nSaved in {a.out}. The sound is gone." + (f" Not done: {', '.join(wrong)}." if wrong else ""), flush=True)


if __name__ == "__main__":
    main()
