"""Plays a whole beat, records it, and confirms that every planned drum is heard at its right level.

Each drum is first recorded struck alone, with the same knobs. From those, what the beat should sound like is worked
out, hit by hit. A hit is missing when the recording is nearer to the beat without it than to the beat with it. This
catches what reading the notes sent can't: drums that silence each other, a knob or kit that mutes one.

A quiet drum under a loud one can't be judged from one strike. Where that leaves a doubt, the same drums are struck
together again and again, with it and without it: it has to add what it should, well clear of the wavering.

    report = check(box, set_up, notes)     notes: [(seconds, drum, strength)]
"""
import sys
import time
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfiltfilt

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE)]

FRAME = 0.005
SPAN = 80                                    # frames of each hit that are compared: 0.4 s
BANDS = ((30, 80), (80, 180), (180, 360), (360, 1000), (1000, 2500), (2500, 5000), (5000, 9000), (9000, 18000))
SLACK = 2                                    # frames a single hit may sit off the rest: 10 ms
OFF = 6.0                                    # dB from what it should be that counts as the wrong level


def powers(y, rate):
    """(frames, bands) of mean power."""
    y = np.asarray(y, float) - np.median(y)
    n = int(FRAME * rate)
    m = len(y) // n
    out = []
    for lo, hi in BANDS:
        p = sosfiltfilt(butter(3, [lo, min(hi, rate * 0.45)], "bandpass", fs=rate, output="sos"), y) ** 2
        out.append(p[:m * n].reshape(m, n).mean(1))
    return np.array(out).T


def from_onset(p, floor):
    """The SPAN frames of one hit from where it starts."""
    loud = p.sum(1)
    above = np.flatnonzero(loud > max(0.02 * loud.max(), 4 * floor.sum()))
    start = int(above[0]) if len(above) else 0
    out = np.zeros((SPAN, p.shape[1]))
    part = np.maximum(p[start:start + SPAN] - floor, 0)
    out[:len(part)] = part
    return out


def starts(seen, notes, templates):
    """The frame each note falls on in the recording, allowing for delay and for two clocks running apart."""
    loud = np.sqrt(seen.sum(1))
    want = np.zeros(int(max(t for t, _, _ in notes) / FRAME) + SPAN + 1)
    for t, drum, level in notes:
        i = int(round(t / FRAME))
        want[i:i + SPAN] += templates[drum, level].sum(1)
    want = np.sqrt(want)

    def lag(a, z, lo, hi):
        part = want[a:z] - want[a:z].mean()
        score = lambda k: float(part @ loud[a + k:a + k + len(part)]) if 0 <= a + k <= len(loud) - len(part) else -np.inf
        return max(range(lo, hi), key=score)

    # the recording starts just before the beat: a wider search could land a whole beat out on a steady intro
    first = lag(0, min(len(want), int(20 / FRAME)), -int(0.05 / FRAME), int(0.4 / FRAME))
    block = int(20 / FRAME)
    at, shift = [], []
    for a in range(0, len(want) - SPAN, block):
        z = min(len(want), a + block)
        at.append((a + z) / 2)
        shift.append(lag(a, z, first - 16, first + 17))
    line = np.polyfit(at, shift, 1) if len(at) > 1 else (0, shift[0] if shift else first)
    return [int(round(t / FRAME + np.polyval(line, t / FRAME))) for t, _, _ in notes]


def judge(seen, notes, templates, floor):
    """seen and floor as powers() gives them. Returns {drum: {planned, heard, missing, unclear, off dB, at}}."""
    where = starts(seen, notes, templates)
    total = np.zeros((max(len(seen), max(where) + SPAN), seen.shape[1])) + floor
    for i, (_, drum, level) in zip(where, notes):
        total[max(i, 0):i + SPAN] += templates[drum, level][max(-i, 0):]
    report, struck = {}, {}
    for t, drum, level in notes:
        struck.setdefault(round(t / FRAME), set()).add((drum, level))
    for i, (t, drum, level) in zip(where, notes):
        r = report.setdefault(drum, {"planned": 0, "heard": 0, "missing": 0, "unclear": 0, "off dB": [], "at": []})
        r["planned"] += 1
        with_what = tuple(sorted(struck[round(t / FRAME)]))
        doubt = r.setdefault("doubt", {})
        if i < 0 or i + SPAN > len(seen):
            r["missing"] += 1
            r["at"].append(round(t, 2))
            continue
        own = templates[drum, level]
        with_it = total[i:i + SPAN]
        without = np.maximum(with_it - own, floor)
        tells = (own > without) & (own > 0.02 * own.max())    # where this drum at least doubles what is there
        if tells.sum() < 3:
            doubt[with_what] = doubt.get(with_what, 0) + 1
            r["unclear"] += 1
            continue
        got = max(seen[k:k + SPAN][tells].sum()
                  for k in range(max(i - SLACK, 0), min(i + SLACK, len(seen) - SPAN) + 1))
        a, b = with_it[tells].sum(), without[tells].sum()
        if got < np.sqrt(a * b):
            doubt[with_what] = doubt.get(with_what, 0) + 1
            r["missing"] += 1
            r["at"].append(round(t, 2))
        else:
            r["heard"] += 1
            r["off dB"].append(10 * np.log10(got / a))
    for r in report.values():
        r["off dB"] = round(float(np.median(r["off dB"])), 1) if r["off dB"] else None
        r["at"] = r["at"][:8]
    return report


def adds(every, rest, alone, floor):
    """What one drum adds to the others, in the band where that shows best.

    every, rest, alone are (strikes, spans, bands) of power: all of them struck, all but this one, this one by itself.
    Returns (what it should add in dB, what it does add, give or take)."""
    best = None
    for w in range(every.shape[1]):
        a, r, e = alone[:, w].mean(0), rest[:, w], every[:, w]
        under = r.mean(0) + floor
        want = 10 * np.log10((under + a) / under)
        got = 10 * np.log10((e.mean(0) + floor) / under)
        noise = 10 / np.log(10) * np.sqrt(e.var(0) / len(e) + r.var(0) / len(r)) / under
        b = int(np.argmax(want / (noise + 0.05)))
        if best is None or want[b] / (noise[b] + 0.05) > best[0]:
            best = (want[b] / (noise[b] + 0.05), float(want[b]), float(got[b]), float(noise[b]))
    return best[1:]


def settle(report, together):
    """together(drums struck at once, which one) gives adds(). A doubtful drum is confirmed only if it adds what it
    should in every company it was doubted in. One missing more often than not stays missing."""
    for drum, r in report.items():
        doubt = r.get("doubt", {})
        if not doubt or r["missing"] * 2 > r["planned"]:
            continue
        for company in doubt:
            want, got, noise = together(company, drum)
            if not (got >= 0.5 * want and got > 4 * noise and want > 4 * noise):
                break
        else:
            r["together"] = sum(doubt.values())
            r["missing"] = r["unclear"] = 0
    return report


def faults(report):
    """In plain words, what is wrong. Nothing means the beat is all there."""
    out = []
    for drum, r in report.items():
        if r["missing"]:
            out.append(f"{drum}: {r['missing']} of {r['planned']} not heard, first at {r['at'][0]} s")
        elif not r["heard"] and not r.get("together"):
            out.append(f"{drum}: can't be told apart from what is struck with it, so not confirmed")
        elif r["off dB"] is not None and abs(r["off dB"]) > OFF:
            out.append(f"{drum}: heard, but {r['off dB']:+.0f} dB from its level struck alone")
    return out


def check(box, set_up, notes, ears=None):
    """set_up(box) loads the sound. Records each drum alone, then every note of the beat. Returns the report."""
    import drumlogue as d
    import hear
    ears = ears or hear.Ears()
    set_up(box)
    time.sleep(d.LOADING)
    rate = hear.RATE
    templates = {}
    try:
        with ears.stream() as stream:
            stream.read(rate // 5)
            floor = np.median(powers(stream.read(rate // 2)[0][:, hear.INPUT - 1], rate), axis=0)
            for drum, level in sorted({(n, v) for _, n, v in notes}):
                y = ears.hit(stream, lambda: box.on(drum, level), lambda: box.off(drum), d.HELD.get(drum, d.SHORT))
                templates[drum, level] = from_onset(powers(y, rate), floor)
        set_up(box)                                  # silence whatever still rings
        time.sleep(d.LOADING)
        notes = sorted(notes)
        y = ears.listen(notes[-1][0] + 1.5, lambda: d.play(box, notes))
        report = judge(powers(y, rate), notes, templates, floor)
        if not any(r.get("doubt") for r in report.values()):
            return report
        set_up(box)
        time.sleep(d.LOADING)
        with ears.stream() as stream:
            def strikes(hits, times):
                out = []
                for _ in range(times):
                    y = ears.hit(stream, lambda: [box.on(n, v) for n, v in hits],
                                 lambda: [box.off(n) for n, _ in hits], d.SHORT)
                    p = from_onset(powers(y, rate), floor)
                    out.append((p[:12].sum(0), p[:40].sum(0)))          # the first 60 ms, the first 200
                return np.array(out)

            def together(company, drum):
                rest = [h for h in company if h[0] != drum]
                return adds(strikes(company, 12), strikes(rest, 12),
                            strikes([h for h in company if h[0] == drum], 6), floor)

            settle(report, together)
    finally:
        box.quiet()
    return report
