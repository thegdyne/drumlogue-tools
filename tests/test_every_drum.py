"""Checks tools/every_drum.py on made-up drums, where every hit is known. Needs no record, drum machine or splitter.

    <python with numpy and scipy> tests/test_every_drum.py
"""
import json
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy.signal import butter, resample_poly, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import capture
import every_drum as e

R, BPM = e.RATE, 129.0
STEP = 60 / BPM / 4
luck = np.random.default_rng(3)


def seconds(s):
    return np.arange(int(s * R)) / R


def band(x, lo, hi):
    return sosfilt(butter(2, [lo, hi], "bandpass", fs=R, output="sos"), x)


def drop(hz, more, ring, length):
    t = seconds(length)
    return np.sin(2 * np.pi * (hz * t + more * .03 * (1 - np.exp(-t / .03)))) * np.exp(-t / ring)


def snare():
    t = seconds(.25)
    return .6 * np.sin(2 * np.pi * 185 * t) * np.exp(-t / .05) + .5 * band(luck.normal(size=len(t)), 1500, 9000) * np.exp(-t / .07)


def clap():
    t = seconds(.25)
    shape = sum(np.where(t >= d, np.exp(-(t - d) / .006), 0) for d in (0, .011, .022)) + np.where(t >= .03, .7 * np.exp(-(t - .03) / .05), 0)
    return band(luck.normal(size=len(t)), 800, 3000) * shape * .8


def rim():
    t = seconds(.06)
    return (np.sin(2 * np.pi * 1700 * t) + .7 * np.sin(2 * np.pi * 480 * t)) * np.exp(-t / .008) * .6


def hat(ring):
    t = seconds(ring * 6)
    return band(luck.normal(size=len(t)), 7000, 16000) * np.exp(-t / ring) * .15


DRUMS = {"kick": ("kick", lambda: drop(50, 110, .1, .35), "kick"), "snare": ("snare", snare, "snare"),
         "clap": ("snare", clap, "clap"), "rim": ("toms", rim, "rim"), "tom": ("toms", lambda: drop(110, 40, .09, .3), "tom"),
         "closed": ("hh", lambda: hat(.02), "closed hat"), "open": ("ride", lambda: hat(.12), "open hat")}
BEATS = [[{"kick": [1, 4, 9], "snare": [5, 13], "rim": [7, 11], "closed": [1, 3, 7, 9, 11], "open": [15]},
          {"kick": [1, 11], "clap": [5, 13], "tom": [14, 16], "closed": [1, 3, 7, 9]}],
         [{"kick": [1, 7, 11], "snare": [5, 13], "tom": [8], "closed": [3, 7, 11], "open": [9]},
          {"kick": [1, 3, 9], "snare": [5], "clap": [13], "rim": [4, 15], "closed": [1, 7, 11]}]]


def track(beat, bars, lead):
    """(parts, hits): a made-up track, its drums already apart, and what was played in it."""
    parts = {p: np.zeros((int((bars * 16 * STEP + 1) * R), 2)) for p in e.PARTS}
    hits = []
    for bar in range(lead, bars - 2):
        for drum, steps in beat[bar % 2].items():
            if (bar // 8) % 4 == 2 and drum in ("kick", "tom"):        # something for the shape of the whole track
                continue
            part, sound, called = DRUMS[drum]
            for s in steps:
                t, y = .3 + (bar * 16 + s - 1) * STEP, sound() * luck.uniform(.7, 1)
                parts[part][int(t * R):int(t * R) + len(y)] += y[:, None] * .5
                hits.append((called, t, bar, s))
    return parts, hits


def found(listed, played):
    wrong = []
    for called in {h[0] for h in played}:
        mine = [(h["bar"], h["step"]) for h in listed if h["drum"] == called]
        real = [(b, s) for c, _, b, s in played if c == called]
        hit, extra = len(set(mine) & set(real)) / len(real), len(set(mine) - set(real)) / len(real)
        print(f"  {called:11} {hit:4.0%} found, {extra:3.0%} extra")
        if hit < .9 or extra > .05:
            wrong.append(called)
    return wrong


def main():
    wrong = []
    with tempfile.TemporaryDirectory() as d:
        d, tracks, made, heard = Path(d), [], [], [np.zeros((R * 2, 2))]
        for n, lead in ((0, 0), (1, 8)):
            parts, hits = track(BEATS[n], 48, lead)
            mix = sum(parts.values())
            folder = d / f"track {n + 1}"
            folder.mkdir()
            lanes = {"kick": "kick", "snare": "snare", "closed hat": "hat"}
            (folder / "hits.json").write_text(json.dumps({"bpm": BPM, "hits": {lane: [
                {"time": t + .004 * (lane == "hat"), "bar": b, "step": s} for c, t, b, s in hits if c == drum]
                for drum, lane in lanes.items()}}))
            level = {f"drums {lo}-{hi}": np.diff(np.round(2000 * np.log10(v + 1e-5)).astype("int32"), prepend=0).astype("int16")
                     for (lo, hi), v in zip(capture.BANDS, capture.loudness_of(mix, R))}
            np.savez(folder / "curves.npz", **level)
            tracks.append(folder)
            made.append((parts, hits))
            heard += [mix, np.zeros((int(R * 1.7), 2))]
        x = resample_poly(np.concatenate(heard), 160, 147, axis=0)     # played at 48 kHz, one after the other
        now = iter(made)

        def split(drums):
            """Gives each part as it was made, set where the track was found to be."""
            parts, _ = next(now)
            mix = sum(parts.values()).mean(1)
            there = capture.best_lag(drums.mean(1), mix, 0, R * 3)[0]
            out = {}
            for p, y in parts.items():
                z = np.zeros((len(drums), 2))
                a, b = max(0, there), max(0, -there)
                m = min(len(z) - a, len(y) - b)
                z[a:a + m] = y[b:b + m]
                out[p] = z
            return out

        capture.separate = lambda sound, rate: {"drums": sound}
        failed = e.all_tracks(tracks, x, 48000, split, d / "out")
        wrong += failed
        for folder, (_, hits) in zip(tracks, made):
            if folder.name not in failed:
                print(folder.name)
                wrong += found(json.loads((d / "out" / f"{folder.name}.json").read_text())["hits"], hits)
                with np.load(d / "out" / f"{folder.name}-curves.npz") as z:
                    if len(z.files) != len(e.PARTS) * len(e.BANDS):
                        wrong.append("curves")
        if list((d / "out").glob("*.wav")):
            wrong.append("sound was saved")
        print("A track cut short:")
        if e.all_tracks(tracks[:1], x[:48000 * 30], 48000, None, d / "short") != ["track 1"]:
            wrong.append("a short track was taken as whole")
        print("The wrong track:")
        if e.all_tracks(tracks[1:], x[:int(48000 * 92)], 48000, None, d / "other") != ["track 2"]:
            wrong.append("another track was taken for this one")
    sys.exit(f"WRONG: {wrong}" if wrong else print("\nAll right."))


if __name__ == "__main__":
    main()
