"""How another instrument that follows the clock sits against the drums, both heard through the M6.

Play tools/hats-on-beat.json, a closed hat on every beat and nothing else. Start this before it, so that the first
hat heard is beat 1 of bar 1. How to run it: docs/CLOCK.md. The other instrument plays through the computer (the M6's loopback) a figure that repeats every
two bars, on the 16ths given.

    against.py record NAME SECONDS      records, then measures
    against.py measure NAME [MORE_MS]   measures a kept take again; MORE_MS is added to the other instrument

The offset is as heard: where each lands in the M6's own mix of inputs and computer sound, so its INPUT and PLAYBACK
knob must be in the middle. Plus is the other instrument late.
"""
import json
import sys
import time
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent.parent))
import hear

DRUMS, OTHER, MIX = 5, 7, 9      # M6 channels: the drumlogue, computer sound alone, inputs and computer sound mixed
FIGURE = (0, 2, 4, 8, 10, 12, 16, 18, 24, 26, 28)    # 16ths of two bars that have a note
CHANNELS = (DRUMS, OTHER, MIX)


def record(name, seconds):
    ears = hear.Ears()
    n = int(seconds * hear.RATE)
    take, at, bad = np.zeros((n, len(CHANNELS)), np.float32), [0], []

    def got(data, frames, info, status):
        if status:
            bad.append(str(status))
        some = min(frames, n - at[0])
        take[at[0]:at[0] + some] = data[:some, [c - 1 for c in CHANNELS]]
        at[0] += some

    with ears.sd.InputStream(samplerate=hear.RATE, device=ears.device, channels=max(CHANNELS), dtype="float32",
                             callback=got):
        print(f"recording {seconds:g} s", flush=True)
        while at[0] < n:
            time.sleep(0.2)
    if bad:
        print(f"THE RECORDING DROPPED SAMPLES {len(bad)} times")
    path = hear.SOUNDS / "clock" / f"{name}.wav"
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(len(CHANNELS))
        f.setsampwidth(3)
        f.setframerate(hear.RATE)
        for i in range(0, n, 10 * hear.RATE):
            whole = (np.clip(take[i:i + 10 * hear.RATE], -1, 1) * (2 ** 23 - 1)).astype("<i4")
            f.writeframes(whole.reshape(-1, 1).view(np.uint8)[:, :3].tobytes())


def load(name):
    with wave.open(str(hear.SOUNDS / "clock" / f"{name}.wav")) as f:
        raw = np.frombuffer(f.readframes(f.getnframes()), np.uint8).reshape(-1, 3)
    whole = np.zeros((len(raw), 4), np.uint8)
    whole[:, 1:] = raw
    return (whole.view("<i4").reshape(-1, len(CHANNELS)) / 2.0 ** 31).astype(np.float32)


def mix_lag(part, mix, around):
    """Samples by which `part` shows later in the mix, from a few seconds where it sounds."""
    a, b = part[around:around + 4 * hear.RATE], mix[around:around + 4 * hear.RATE]
    lags = range(-1500, 1501)
    scores = [float(a[1500:-1500] @ b[1500 + k:len(b) - 1500 + k]) for k in lags]
    best = int(np.argmax(np.abs(scores)))
    return lags[best], abs(scores[best]) / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-12)


def hats(y):
    """Seconds of each drum hit: the first sample over a fifth of that hit's own top."""
    y = y - np.median(y)
    loud = np.abs(y)
    line = 0.25 * np.percentile(loud, 99.9)
    found, i = [], 0
    while True:
        over = np.flatnonzero(loud[i:i + 10 * hear.RATE] > line)
        if not len(over):
            if (i := i + 10 * hear.RATE) >= len(y):
                return np.array(found)
            continue
        i += over[0]
        a = max(i - hear.RATE // 100, 0)
        piece = loud[a:i + hear.RATE // 25]
        found.append((a + int(np.argmax(piece > 0.2 * piece.max()))) / hear.RATE)
        i += int(0.3 * hear.RATE)


def onset(y, at, floor):
    """Seconds of the note that starts near `at`, or None. `y` has no offset in it. A note has to reach, within 4 ms,
    twice anything in the 12 ms before (the last one, dying away, doesn't), and starts where it first passes a
    fifth of its own top, as a drum hit does."""
    i, ms = int(at * hear.RATE), hear.RATE // 1000
    if i - 60 * ms < 0 or i + 75 * ms > len(y):
        return None
    loud = np.abs(y[i - 60 * ms:i + 75 * ms])
    before = np.lib.stride_tricks.sliding_window_view(loud, 12 * ms).max(1)     # before[k]: the 12 ms from k
    after = np.lib.stride_tricks.sliding_window_view(loud, 4 * ms).max(1)
    a, z = 20 * ms, 115 * ms                                                    # 40 ms early to 55 ms late
    jump = np.flatnonzero(after[a:z] > np.maximum(floor, 2.0 * before[a - 12 * ms:z - 12 * ms]))
    if not len(jump):
        return None
    first = a + int(jump[0])                                                    # up to 4 ms before the note
    top = loud[first:first + 20 * ms].max()
    return (i - 60 * ms + first + int(np.argmax(loud[first:first + 20 * ms] > 0.2 * top))) / hear.RATE


def measure(name, more=0.0, say=print):
    y = load(name)
    drums, other, mix = (y[:, c] - np.median(y[:, c]) for c in range(3))
    hit = hats(drums)
    if len(hit) < 8:
        return say(f"Only {len(hit)} drum hits heard.")
    beat = float(np.median(np.diff(hit)))
    index = np.concatenate([[0], np.cumsum(np.round(np.diff(hit) / beat))])
    b, a = np.polyfit(index, hit, 1)
    residue = 1000 * (hit - a - b * index)
    say(f"drums: {len(hit)} hits, {int(index[-1]) + 1 - len(hit)} missing, {60 / b:.3f} BPM by the card, "
        f"spread sd {residue.std():.2f} ms, worst {np.abs(residue).max():.2f}")
    loudest = np.flatnonzero(np.abs(other) > 0.2 * np.percentile(np.abs(other), 99.9))
    if not len(loudest):
        return say("Nothing heard from the computer's side.")
    part = int(loudest[0]) + hear.RATE
    lag_drums, how_drums = mix_lag(drums, mix, int(hit[2] * hear.RATE))
    lag_other, how_other = mix_lag(other, mix, part)
    say(f"in the mix: drums {lag_drums} samples later (match {how_drums:.2f}), computer {lag_other} (match {how_other:.2f})")
    heard = (lag_other - lag_drums) / hear.RATE + more / 1000

    def grid(q):
        """Where quarter q of the song is, by the drum hits within 20 s of it."""
        near = np.abs(index - q) * b < 20
        if near.sum() < 8:
            return a + b * q
        slope, start = np.polyfit(index[near], hit[near], 1)
        return start + slope * q

    floor = 0.1 * np.percentile(np.abs(other), 99.9)
    last = min(int((len(y) / hear.RATE - a) / b * 4), int(index[-1] * 4) + 3)
    found = {}
    for n in range(last):
        at = grid(n / 4)
        if (t := onset(other, at - heard, floor)) is not None:
            found[n] = 1000 * (t + heard - at)
    if not found:
        return say("No notes found.")
    share = {turn: sum((n - turn) % 32 in FIGURE for n in found) / len(found) for turn in range(32)}
    turn = max(share, key=share.get)
    due = [n for n in range(min(found), max(found) + 1) if n % 32 in FIGURE]
    notes = {n: ms for n, ms in found.items() if n % 32 in FIGURE}
    off = np.array(list(notes.values()))
    say(f"bar 1: the figure sits {turn} 16ths after the drums' bar 1 ({100 * share[turn]:.0f}% of notes fit, "
        f"{100 * share[0]:.0f}% at 0); first note at 16th {min(found)}")
    say(f"notes: {len(notes)} of {len(due)} due heard. Offset median {np.median(off):+.2f} ms, sd {off.std():.2f}, "
        f"1% to 99% {np.percentile(off, 1):+.2f} to {np.percentile(off, 99):+.2f}, worst {off[np.abs(off - np.median(off)).argmax()]:+.2f}")
    span = 30 if (max(notes) - min(notes)) * b / 4 > 90 else 5
    by = {}
    for n, ms in notes.items():
        by.setdefault(int((n - min(notes)) * b / 4 // span), []).append(ms)
    mids = [float(np.median(v)) for _, v in sorted(by.items()) if len(v) >= 8]
    if mids:
        say(f"drift: medians of {span} s stretches go from {min(mids):+.2f} to {max(mids):+.2f} ms "
            f"(first {mids[0]:+.2f}, last {mids[-1]:+.2f}), {len(mids)} stretches")
    return float(np.median(off))


if __name__ == "__main__":
    what, name = sys.argv[1], sys.argv[2]
    if what == "record":
        record(name, float(sys.argv[3]))
        measure(name)
    else:
        measure(name, float(sys.argv[3]) if len(sys.argv) > 3 else 0.0)
