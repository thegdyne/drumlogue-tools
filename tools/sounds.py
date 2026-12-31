"""Finds out for itself how many drum sounds a beat has, when each plays, and where the pattern changes.

It works on loudness in bands over time, which is all that has to be kept of a record: numbers, never sound.

    found = study(power, rate, hz, starts, bar)
    power   bands x frames, the power in each band        rate  frames a second
    hz      the middle of each band                       starts, bar  when each bar starts, and how long it is

Sounds that are struck together are told apart if each is also heard without the other. Two that only ever come
together look like one sound, and no amount of listening to the mix can split them for certain.
"""
import numpy as np

SEGMENTS = ((0.0, 0.2), (0.2, 0.5), (0.5, 0.9))  # of a step: the strike, and what follows
MOST = 9
WORTH = 0.015         # one more sound must explain this share of what one sound alone leaves unexplained
HIGH = 4000.0


def slots(power, rate, starts, bar):
    """What rose at each sixteenth: (slots x bands x segments) of power over what was there just before."""
    step = bar / 16
    times = np.array([s + k * step for s in starts for k in range(16)])
    out = np.zeros((len(times), len(power), len(SEGMENTS)))
    frames = power.shape[1]
    for n, t in enumerate(times):
        i = int(round(t * rate))
        if i < 0 or i + int(step * rate) >= frames:
            continue
        before = np.median(power[:, max(0, i - int(0.03 * rate)):max(1, i - int(0.008 * rate))], axis=1)
        for k, (a, z) in enumerate(SEGMENTS):
            seg = power[:, max(0, i + int((a * step - 0.006) * rate)):i + int(z * step * rate)]
            out[n, :, k] = np.maximum(seg.mean(1) - before, 0)
    return out, times


def factor(v, k, turns=300, seed=0):
    """v (slots x features) as strengths (slots x k) times shapes (k x features), none below zero."""
    rng = np.random.default_rng(seed)
    first = [int(np.argmax(v.sum(1)))]                             # start from the slots least like each other
    unit = v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-12)
    loud = v.sum(1) > 0.15 * np.percentile(v.sum(1), 99)
    while len(first) < k:
        alike = (unit @ unit[first].T).max(1)
        alike[~loud] = 2
        first.append(int(np.argmin(alike)))
    h = v[first] + 0.02 * v.mean(0) + 1e-9
    w = rng.random((len(v), k)) * 0.5 + 0.5
    for _ in range(turns):
        r = v / (w @ h + 1e-12)
        w *= (r @ h.T) / (h.sum(1) + 1e-12)
        r = v / (w @ h + 1e-12)
        h *= (w.T @ r) / (w.sum(0)[:, None] + 1e-12)
    model = w @ h + 1e-12
    wrong = float(np.sum(v * np.log((v + 1e-12) / model) - v + model))
    return w, h, wrong


def find(v):
    """How many sounds there are, their shapes, and how strongly each is in every slot."""
    used = v.reshape(len(v), -1) ** 0.25                       # so that the quiet sounds count beside the loud ones
    total = used.sum(1)
    used = np.where((total > 0.08 * np.percentile(total, 98))[:, None], used, 0)
    tries = [min((factor(used, k, seed=s) for s in range(2)), key=lambda t: t[2]) for k in range(1, MOST + 1)]
    k = 1
    while k < MOST and tries[k - 1][2] - tries[k][2] > WORTH * tries[0][2]:
        k += 1
    w, h, _ = tries[k - 1]
    w, h = peel(w, h)
    size = np.linalg.norm(h, axis=1)
    return w * size, h / size[:, None]


def peel(w, h):
    """A sound that has a whole other one inside it is really the two struck together: take the other one out."""
    w, h = w.copy(), h.copy()
    for _ in range(2):
        for k in range(len(h)):
            for j in range(len(h)):
                strong = h[j] > 0.3 * h[j].max()
                if k == j or h[k].sum() < h[j].sum():
                    continue
                share = float(np.percentile(h[k][strong] / h[j][strong], 15))
                if share > 0.45:
                    h[k] = np.maximum(h[k] - min(share, 1.0) * h[j], 0)
                    w[:, j] += min(share, 1.0) * w[:, k]
    return w, h


def played(w):
    """Which slots each sound is in: where it is a fair part of its own usual strength."""
    out = np.zeros(w.shape, bool)
    for k in range(w.shape[1]):
        some = w[:, k][w[:, k] > 0.05 * w[:, k].max()]
        usual = np.percentile(some, 90) if len(some) else 1
        out[:, k] = w[:, k] > 0.45 * usual
    return out


def describe(shape, bands, hz):
    """Where one sound sits: its middle, and the highest band within 24 dB of its strongest."""
    p = (shape.reshape(bands, len(SEGMENTS)) ** 4)
    strike = p[:, 0] + p[:, 1]
    middle = float(np.exp((strike * np.log(hz)).sum() / strike.sum()))
    top = float(max(f for f, x in zip(hz, strike) if x > strike.max() * 10 ** -2.4))
    return {"middle Hz": round(middle), "reaches Hz": round(top),
            "rings on": round(float(p[:, 2].sum() / (p[:, :2].sum() + 1e-12)), 2)}


def opens(power, rate, hz, times, here, step):
    """For a high sound: how fast each of its strikes dies, in dB a second, read up to the next strike or less."""
    high = power[np.array(hz) >= HIGH].sum(0)
    out = {}
    for n in here:
        i = int(round(times[n] * rate))
        seg = high[max(0, i - int(0.005 * rate)):i + int(0.95 * step * rate)]
        if len(seg) < 20:
            continue
        before = np.median(high[max(0, i - int(0.03 * rate)):max(1, i - int(0.008 * rate))])
        seg = np.maximum(seg - before, 0)                # what was already ringing is not this strike's
        e = 10 * np.log10(np.convolve(seg, np.ones(8) / 8, "same") + 1e-14)
        peak = int(np.argmax(e[:int(0.5 * len(e))]))
        tail = e[peak + int(0.008 * rate):-4]
        if len(tail) >= 12:
            out[n] = float(np.polyfit(np.arange(len(tail)) / rate, tail, 1)[0])
    return out


def two_kinds(slopes):
    """The strikes that ring on, if the decays fall into two clear groups. Otherwise none."""
    if len(slopes) < 16:
        return set()
    x = np.array(list(slopes.values()))
    ring = np.log(np.maximum(-x, 8.0))                              # fall rate: small means it rings on
    a, b = np.percentile(ring, [5, 95])
    for _ in range(30):
        near = np.abs(ring - a) < np.abs(ring - b)
        if near.all() or not near.any():
            return set()
        a, b = ring[near].mean(), ring[~near].mean()
    spread = np.sqrt((((ring[near] - a) ** 2).sum() + ((ring[~near] - b) ** 2).sum()) / len(ring))
    apart = b - a
    if apart < np.log(1.8) or apart < 3 * spread or min(near.sum(), (~near).sum()) < 0.04 * len(ring):
        return set()
    return {n for n, is_open in zip(slopes, near) if is_open}


def tail_of(k, on, every):
    """The lower sound that a high one only ever comes with, both ways round: then it is that one's tail."""
    for j, a in enumerate(every):
        both = (on[:, k] & on[:, j]).sum()
        if j != k and a["middle Hz"] < every[k]["middle Hz"] and a["middle Hz"] >= 150 \
                and both > 0.85 * on[:, k].sum() and both > 0.6 * on[:, j].sum():
            return j
    return None


def sections(on, bars, span=8, least=4):
    """Where the pattern changes and stays changed. on is slots x sounds. Returns [(first bar, bar after)].

    At each bar line, how often every sound is on every step is compared between the bars before and the bars after,
    odd and even bars apart. A patchy sound differs a little everywhere; a real change differs a lot in one place."""
    grid = on[:bars * 16].reshape(bars, 16, -1).astype(float)
    score = np.zeros(bars)
    for b in range(6, bars - 5):        # fewer bars than that either side is chance
        a, z = max(0, b - span), min(bars, b + span)
        for k in range(grid.shape[2]):
            moved = 0.0
            for par in (0, 1):
                before = grid[[p for p in range(a, b) if p % 2 == par], :, k]
                after = grid[[p for p in range(b, z) if p % 2 == par], :, k]
                if len(before) and len(after):
                    d = np.abs(after.mean(0) - before.mean(0))
                    moved += float(d[d > 0.7].sum()) / 2
            score[b] = max(score[b], moved)
    # where several bar lines score, the one where the two bars either side differ most is the line itself
    sharp = np.array([np.abs(grid[b:b + 2] - grid[max(0, b - 2):b]).sum() if 2 <= b <= bars - 2 else 0
                      for b in range(bars)])
    cuts = []
    for b in sorted(np.flatnonzero(score >= 2), key=lambda b: (-sharp[b], -score[b], b)):
        if all(abs(b - c) >= least for c in cuts):
            cuts.append(int(b))
    cuts = [0] + sorted(cuts)
    return list(zip(cuts, cuts[1:] + [bars]))


def joined(hits, least=1.0, odd=3.5):
    """Which hits of one drum have something else in them. hits is (hits x bands), the power each one added.

    A drum struck harder rises in every band alike. A second drum joining raises only some. So each hit is set against
    a plain one, allowing for how hard it was struck, and what is left over is looked at. A rise counts if it is at
    least `least` dB and well outside how much that band wavers from hit to hit.
    Returns (True for each hit with more in it, the extra power of those in each band)."""
    hits = np.asarray(hits, float)
    plain = np.median(hits, axis=0)
    strong = plain > 0.01 * plain.max()
    for _ in range(3):
        hard = np.median(hits[:, strong] / plain[strong], axis=1)           # the rise that every band shares
        plain = np.median(hits / np.maximum(hard, 1e-6)[:, None], axis=0)
    floor = 0.01 * plain.max()                      # a band with next to nothing in it can't be judged by its ratio
    want = plain * np.maximum(hard, 1e-6)[:, None]
    rise = 10 * np.log10((hits + floor) / (want + floor))
    waver = 1.4826 * np.median(np.abs(rise - np.median(rise, axis=0)), axis=0)
    over = rise > np.maximum(least, odd * waver)
    more = over.any(1)
    if not more.any():
        return more, np.zeros(hits.shape[1])
    extra = np.median(np.maximum(hits - want, 0)[more], 0)
    return more, np.where(over[more].mean(0) > 0.5, extra, 0)


def study(power, rate, hz, starts, bar):
    v, times = slots(power, rate, starts, bar)
    w, shapes = find(v)
    on = played(w)
    order = np.argsort([describe(s, len(power), hz)["middle Hz"] for s in shapes])
    on, w, shapes = on[:, order], w[:, order], shapes[order]
    sounds = []
    columns = []
    every = [describe(s, len(power), hz) for s in shapes]
    tails = {k: tail_of(k, on, every) for k, a in enumerate(every) if a["middle Hz"] >= HIGH}
    tails = {k: j for k, j in tails.items() if j is not None}
    long = [k for k, a in enumerate(every) if a["middle Hz"] >= HIGH and a["rings on"] > 0.3 and k not in tails]
    for k in range(on.shape[1]):
        about = every[k]
        here = np.flatnonzero(on[:, k])
        ringing = set()
        if k in tails:
            about = {**about, "kind": "tail", "of": int(tails[k])}
        elif long and about["middle Hz"] >= HIGH:       # an open one was found by itself: don't count it twice
            about = {**about, "kind": "open" if k in long else "closed"}
            if k not in long:
                on[:, k] &= ~on[:, long].any(1)
        elif about["middle Hz"] >= HIGH / 2:
            alone = [n for n in here if not on[n, :k].any()]     # nothing lower struck with it to confuse the fall
            ringing = two_kinds(opens(power, rate, hz, times, alone, bar / 16))
        if ringing:
            shut = on[:, k].copy()
            shut[list(ringing)] = False
            columns += [shut, on[:, k] & ~shut]
            sounds += [{**about, "kind": "closed"}, {**about, "kind": "open"}]
        else:
            columns.append(on[:, k])
            sounds.append(about)
    on = np.stack(columns, 1)
    bars = len(starts)
    parts = []
    for a, z in sections(on, bars):
        grid = on[a * 16:z * 16].reshape(z - a, 16, -1)
        patterns = []
        for k in range(grid.shape[2]):
            both = [[s + 1 for s in range(16) if len(grid[p::2]) and grid[p::2, s, k].mean() > 0.5] for p in (0, 1)]
            patterns.append(both)
        parts.append({"bars": [a + 1, z], "from s": round(float(starts[a]), 1), "steps": patterns,
                      "level": [round(float(np.median(w[a * 16:z * 16, k][on[a * 16:z * 16, min(k, w.shape[1] - 1)]])), 3)
                                if on[a * 16:z * 16, min(k, w.shape[1] - 1)].any() else 0 for k in range(w.shape[1])]})
    for k, s in enumerate(sounds):
        s["strikes"] = int(on[:, k].sum())
    for k, s in enumerate(sounds):
        here = np.flatnonzero(on[:, k])
        if len(here) >= 8:                              # anything joining some of its hits and not others
            more, extra = joined(v[here, :, 0])
            if 2 <= more.sum() <= 0.75 * len(here) and extra.any():
                s["joined"] = {"steps": sorted({int(n) % 16 + 1 for n in here[more]}), "times": int(more.sum()),
                               "in Hz": [round(float(f)) for f, x in zip(hz, extra) if x > 0.1 * extra.max()]}
    return {"sounds": sounds, "sections": parts, "on": on, "times": times}
