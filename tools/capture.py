"""Hears a track once as it plays, and measures a few real hits of each drum closely. Saves numbers, never sound.

usage: <python with numpy, scipy, torch, demucs> tools/capture.py --track <folder> --out <file.json> [--audio <file>]

--track is a folder that already holds what is known of the track:
  hits.json    every hit of each drum, with its time in seconds, bar and step
  curves.npz   loudness every 1 ms in bands, of the separated drums. It is only used to line the two hearings up.

settings.json names the program that sends the sound being played: 32-bit float stereo on stdout, and "rate <hz>"
once on stderr. See settings.example.json. The sound is held in memory and dropped when the numbers are saved.
"""
import argparse
import json
import subprocess
import sys
import threading
import time
from pathlib import Path

import numpy as np
from scipy.signal import butter, correlate, find_peaks, resample_poly, sosfiltfilt

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import fine

LANES = ("kick", "snare", "hat")
PICKS = 12                   # measured for each drum, the best first: spares, should one turn out wrong
HEARD, ENDED = -70, 8.0      # dB that counts as sound, and seconds of quiet that end a track
CURVE_RATE, CURVE_HOP = 44100, 44
BANDS = ((35, 110), (110, 5000))   # of the saved curves, used to line two hearings up


def saved_loudness(curves):
    """The curves are kept as the change in hundredths of a dB from one point to the next."""
    return [np.sqrt(10 ** (np.cumsum(curves[f"drums {lo}-{hi}"], dtype="int16") / 1000)) for lo, hi in BANDS]


def listen(command, seconds):
    """What the program sends from the first sound until it goes quiet, as (samples, rate)."""
    p = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    rate = [None]

    def news():
        for line in p.stderr:
            words = line.decode(errors="replace").split()
            if words[:1] == ["rate"]:
                rate[0] = int(words[1])
            elif words[:1] == ["error"]:
                print(" ".join(words), flush=True)

    threading.Thread(target=news, daemon=True).start()
    print("READY. Press play now, at the start of the track.", flush=True)
    taken, frames, quiet, told, waited = [], 0, 0.0, 0.0, time.time()
    try:
        while True:
            raw = p.stdout.read(8 * 4096)
            if not raw:
                sys.exit("The listening program stopped.")
            x = np.frombuffer(raw[:len(raw) // 8 * 8], "float32").reshape(-1, 2)
            if rate[0] is None:
                continue
            loud = 10 * np.log10(np.mean(x.astype(float) ** 2) + 1e-24) > HEARD
            if not taken and not loud:
                if time.time() - waited > 900:
                    sys.exit("Nothing was heard. Is it playing, and is listening to it allowed?")
                continue
            if not taken:
                print("hearing it", flush=True)
            taken.append(x.copy())
            frames += len(x)
            quiet = 0.0 if loud else quiet + len(x) / rate[0]
            have = frames / rate[0]
            if have - told > 60:
                told = have
                print(f"{have:.0f} s heard", flush=True)
            if (quiet > ENDED and have > 60) or have > seconds + 30:
                return np.concatenate(taken), rate[0]
    finally:
        p.terminate()


def read_audio(path):
    """A recording as (samples, rate), always two channels."""
    import soundfile
    x, rate = soundfile.read(path, dtype="float64", always_2d=True)
    return (x[:, :2] if x.shape[1] > 1 else np.repeat(x, 2, axis=1)), rate


def keep(x, rate, stems, file):
    """The close curves of the whole record, the drums apart and the rest: numbers only."""
    named = {"record": x, "drums": stems["drums"], "rest": stems["bass"] + stems["other"] + stems["vocals"]}
    step = int(round(0.0005 * rate)) / rate
    np.savez_compressed(file, edges=fine.CLOSE, rate=rate, step=step,
                        **{name: fine.curves(y, rate) for name, y in named.items()})


def separate(x, rate):
    """Drums, bass, other and vocals, at the rate the sound came in."""
    import torch
    from demucs.apply import apply_model
    from demucs.pretrained import get_model
    model = get_model("htdemucs").eval()
    y = resample_poly(x, model.samplerate, rate, axis=0) if rate != model.samplerate else x
    w = torch.from_numpy(y.T.astype("float32").copy())
    mean, std = w.mean(), w.std() + 1e-8
    device = "mps" if torch.backends.mps.is_available() else "cpu"
    with torch.no_grad():
        out = apply_model(model, ((w - mean) / std)[None], device=device)[0]
    stems = {}
    for i, name in enumerate(model.sources):
        s = (out[i].cpu() * std + mean).numpy().T
        stems[name] = resample_poly(s, rate, model.samplerate, axis=0)[:len(x)] if rate != model.samplerate else s
    return stems


def loudness_of(drums, rate):
    """The drums as the saved curves have them: two bands, loudness every 1 ms."""
    mono = resample_poly(drums.mean(1), CURVE_RATE, rate) if rate != CURVE_RATE else drums.mean(1)
    out = []
    for lo, hi in BANDS:
        p = sosfiltfilt(butter(3, [lo, hi], "bandpass", fs=CURVE_RATE, output="sos"), mono) ** 2
        n = len(p) // CURVE_HOP
        out.append(np.sqrt(p[:n * CURVE_HOP].reshape(n, CURVE_HOP).mean(1)))
    return out


def best_lag(new, old, around, reach):
    """How many points later `new` is than `old`, and how well they then agree."""
    score, found = -2.0, around
    a, b = new - new.mean(), old - old.mean()
    c = correlate(a, b, mode="full", method="fft")
    zero = len(b) - 1
    lo, hi = max(0, zero + around - reach), min(len(c), zero + around + reach + 1)
    found = lo + int(np.argmax(c[lo:hi])) - zero
    i, j = max(found, 0), max(-found, 0)
    m = min(len(new) - i, len(old) - j)
    if m > 100:
        score = float(np.corrcoef(new[i:i + m], old[j:j + m])[0, 1])
    return found, score


def line_up(new, old):
    """Where the saved hits fall in this hearing. `new` and `old` are loudness_of two hearings of one track.

    A beat repeats, so the fine detail matches at many places: a bar out looks almost right. So each of those places
    is judged by the shape of the whole track too, loudness over two seconds, which shows where drums come in and
    drop out. Then each half minute is placed again, in case the two ran at slightly different speeds. Returns
    (times, seconds to add at each, agreement of the shapes)."""
    second = int(round(CURVE_RATE / CURVE_HOP))
    step = second // 20

    def shape(curves):
        kept = np.hanning(2 * second)
        return [np.log(np.convolve(c ** 2, kept / kept.sum(), "same") + 1e-6)[::step] for c in curves]

    a, b = shape(new), shape(old)

    def agreement(lag):
        k = int(round(lag / step))
        i, j = max(k, 0), max(-k, 0)
        m = min(len(a[0]) - i, len(b[0]) - j)
        if m < len(b[0]) // 2:
            return -1.0
        return float(np.mean([np.corrcoef(x[i:i + m], y[j:j + m])[0, 1] for x, y in zip(a, b)]))

    detail = sum(correlate(x - x.mean(), y - y.mean(), mode="full", method="fft") for x, y in zip(new, old))
    zero = len(old[0]) - 1
    lo, hi = max(0, zero - 60 * second), min(len(detail), zero + 60 * second)
    near = detail[lo:hi]
    peaks, _ = find_peaks(near, distance=second // 5)
    peaks = peaks[np.argsort(near[peaks])[::-1][:300]]
    scored = [(agreement(p + lo - zero) + 0.3 * near[p] / near[peaks[0]], p + lo - zero) for p in peaks]
    whole = max(scored)[1]
    agree = agreement(whole)
    times, shifts = [], []
    for start in range(0, len(old[1]), 30 * second):
        part = old[1][start:start + 30 * second]
        if len(part) < 10 * second or part.max() < 0.05 * old[1].max():
            continue
        i = max(0, start + whole - second)
        found, score = best_lag(new[1][i:i + len(part) + 2 * second], part, start + whole - i, second // 8)
        if score > 0.4:
            times.append((start + len(part) / 2) / second)
            shifts.append((found + i - start) * CURVE_HOP / CURVE_RATE)
    if not times:
        times, shifts = [0.0], [whole * CURVE_HOP / CURVE_RATE]
    return np.array(times), np.array(shifts), agree


def choose(hits, stems, rate, shift):
    """For each drum, a few hits that are usual for it, with as little else sounding as can be found.

    Only bars where that drum plays regularly are used, and for a hat only bars with a kick or snare too, so that
    stray ticks in an introduction aren't taken for the drum. shift(t) is where a saved time falls now."""
    every = sorted((h["time"] + shift(h["time"]), lane) for lane in LANES for h in hits[lane])
    count = {lane: {} for lane in LANES}
    for lane in LANES:
        for h in hits[lane]:
            count[lane][h["bar"]] = count[lane].get(h["bar"], 0) + 1
    def regular(lane, bar):
        usual = np.median(list(count[lane].values()))
        beside = lane != "hat" or bar in count["kick"] or bar in count["snare"]
        return count[lane].get(bar, 0) >= usual / 2 and beside
    times = np.array([t for t, _ in every])
    rest = (stems["bass"] + stems["other"] + stems["vocals"]).mean(1)
    chosen = {}
    for lane in LANES:
        usual = np.median([h["level_db"] for h in hits[lane]])
        found = []
        for h in hits[lane]:
            t = h["time"] + shift(h["time"])
            if not regular(lane, h["bar"]) or abs(h["level_db"] - usual) > 3 or t < 0.2 or t > len(rest) / rate - 1:
                continue
            together = sum(1 for u, other in every if other != lane and t - 0.12 < u < t + 0.03)
            after = times[times > t + 0.03]
            clear = min(0.8, float(after[0] - t) if len(after) else 0.8)
            around = rest[int(t * rate):int((t + 0.15) * rate)]
            others = 10 * np.log10(np.mean(around ** 2) + 1e-12)
            found.append({"time": t, "bar": h["bar"], "step": h["step"], "together": together, "clear": clear,
                          "others": others})
        found.sort(key=lambda f: (f["together"], -round(f["clear"], 1), f["others"]))
        pool = found[:PICKS * 8]
        for f in pool:                                             # how like the rest of the pool each one is
            at = int(f["time"] * rate)
            f["shape"] = np.array(fine.measure(stems["drums"][at - rate // 10:at + rate // 2], rate, rate // 10,
                                               min(f["clear"], 0.12))["attack dB"])
        strength = np.array([f["shape"].max() for f in pool])
        pool = [f for f, v in zip(pool, strength) if v > np.median(strength) - 5]     # nothing that is hardly there
        middle = np.median([f["shape"] for f in pool], 0)
        pool.sort(key=lambda f: (f["together"], float(np.abs(f["shape"] - middle).mean()) - 8 * f["clear"]))
        chosen[lane] = pool[:PICKS]
    return chosen


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--track", type=Path, required=True)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--audio", type=Path, help="measure this recording instead of listening")
    a.add_argument("--settings", type=Path, default=HERE.parent / "settings.json")
    a = a.parse_args()
    if not a.audio and not a.settings.exists():
        sys.exit(f"There is no {a.settings.name}. Copy settings.example.json and fill it in.")
    saved = json.loads((a.track / "hits.json").read_text())
    with np.load(a.track / "curves.npz") as z:
        curves = {f"drums {lo}-{hi}": z[f"drums {lo}-{hi}"] for lo, hi in BANDS}
    length = len(curves["drums 110-5000"]) * CURVE_HOP / CURVE_RATE
    if a.audio:
        x, rate = read_audio(a.audio)
    else:
        settings = json.loads(a.settings.read_text())
        x, rate = listen([str(Path(settings["hear"][0]).expanduser()), *settings["hear"][1:]], length)
    x = x.astype(float)
    print(f"Heard {len(x) / rate:.0f} s of {length:.0f}. Separating the drums.", flush=True)
    stems = separate(x, rate)
    times, shifts, agree = line_up(loudness_of(stems["drums"], rate), saved_loudness(curves))
    shift = lambda t: float(np.interp(t, times, shifts))
    print(f"Lined up: {shifts.min():+.3f} to {shifts.max():+.3f} s, agreement {agree:.2f}", flush=True)
    if agree < 0.7:
        sys.exit("This doesn't look like the same track from the start. Nothing was saved.")
    a.out.parent.mkdir(parents=True, exist_ok=True)
    keep(x, rate, stems, a.out.with_name(a.out.stem + "-curves.npz"))
    drums = {}
    for lane, picks in choose(saved["hits"], stems, rate, shift).items():
        drums[lane] = []
        for f in picks:
            near = int(f["time"] * rate)
            at = fine.onset(stems["drums"].mean(1), rate, near)
            a0, z0 = max(0, at - rate // 5), at + rate
            one = {"bar": f["bar"], "step": f["step"], "time": round(at / rate, 4), "other drums with it": f["together"],
                   "clear s": round(f["clear"], 3)}
            for name, sound in (("drums apart", stems["drums"]), ("whole record", x)):
                one[name] = fine.measure(sound[a0:z0], rate, at - a0, f["clear"])
            drums[lane].append(one)
        print(f"{lane}: {len(picks)} hits measured", flush=True)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps({"rate": rate, "bpm": saved["bpm"], "heard s": round(len(x) / rate, 1),
                                 "agreement": round(agree, 3),
                                 "shift s": [round(float(v), 4) for v in shifts], "drums": drums}))
    print(f"Saved the numbers to {a.out}. The sound is gone.", flush=True)


if __name__ == "__main__":
    main()
