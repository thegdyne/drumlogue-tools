"""The real structure of a whole track, from its measured hits: cleaned, on the grid.

usage: python3 tools/structure.py <number>=<folder with hits.json> ... --out dna/private/<name>.json

For each drum: the patterns it really plays are those found in several bars. A bar that differs from all of them is
a measuring mistake and becomes the nearest, unless it leads into a new section: the last bar of eight, or where a
drum comes in or leaves. Nothing is added that was not measured. Each step keeps the strength it usually has.
Only rhythm and strengths are written: no names, no times, no sound.
"""
import json
import sys
from collections import Counter
from pathlib import Path
from statistics import median

LANES = ("kick", "snare", "hat", "open hat")
TOP = {"kick": 127, "snare": 110, "hat": 127, "open hat": 110}     # the strength of each drum's loudest step
STRENGTH = ((-9.4, 45), (-6.6, 65), (-4.2, 85), (-2.0, 105), (0.0, 127))  # dB under full, measured on a drumlogue
BRIGHTER = 1.5
ENOUGH = 4                                                          # bars that make a pattern a real one


def standards(patterns):
    """The patterns really played. patterns is a list of frozensets, one a bar."""
    groups = []                                                     # [leader, members]
    for p, _ in sorted(Counter(patterns).items(), key=lambda x: (-x[1], sorted(x[0]))):
        for g in groups:
            if len(p ^ g[0]) <= int(0.15 * len(g[0])) and bool(p) == bool(g[0]):
                g[1].append(p)
                break
        else:
            groups.append([p, [p]])
    count = Counter(patterns)
    found = []
    for leader, members in groups:
        n = sum(count[m] for m in members)
        if n >= ENOUGH:
            found.append((n, frozenset(s for s in range(1, 17) if sum(count[m] for m in members if s in m) * 2 >= n)))
    out = []
    for _, p in sorted(found, key=lambda x: -x[0]):
        if not any(p and len(p ^ kept) == 1 for kept in out):     # one hit short or over a commoner one: a slip
            out.append(p)
    return out or [frozenset()]


def clean_lane(patterns, phrase):
    """One drum's bars with the mistakes out. phrase is the bar (0 to 7) on which its sections start."""
    real = {par: standards(patterns[par::2]) for par in (0, 1)}
    every = real[0] + real[1]
    nearest = lambda p, par: min(real[par], key=lambda s: (len(p ^ s), -len(s & p)))
    snapped = [nearest(p, b % 2) for b, p in enumerate(patterns)]
    out = []
    for b, p in enumerate(patterns):
        if any(len(p ^ s) == 0 for s in every):
            out.append(p)
            continue
        before = snapped[b - 2] if b >= 2 else frozenset()
        after = snapped[b + 2] if b + 2 < len(patterns) else frozenset()
        leads = (b - phrase) % 8 == 7 or len(before ^ after) > 1
        part = any(p < s for s in every)                             # nothing in it that is not usually played
        slip = len(p ^ snapped[b]) == 1 and len(snapped[b]) > 2       # one hit out of a busy bar is a miss, not a fill
        out.append(p if p and not slip and leads and (part or (b - phrase) % 8 == 7) else snapped[b])
    return out


def phrase_start(lanes):
    """On which bar of eight the sections start: where the patterns most often change."""
    changes = Counter()
    for bars in lanes.values():
        for b in range(2, len(bars) - 2):
            if len(bars[b] ^ bars[b - 2]) > 1 and len(bars[b + 2] ^ bars[b]) <= 1:
                changes[b % 8] += 1 + 2 * (not bars[b] or not bars[b - 2])
    return changes.most_common(1)[0][0] if changes else 0


def strength(db):
    """dB under the loudest to 1-127."""
    if db <= STRENGTH[0][0]:
        return STRENGTH[0][1]
    for (a, x), (b, y) in zip(STRENGTH, STRENGTH[1:]):
        if db <= b:
            return round(x + (y - x) * (db - a) / (b - a))
    return STRENGTH[-1][1]


def build(track):
    """track is what hits.json holds. Returns {bpm, bars, clean, heard}."""
    hits = {lane: [] for lane in LANES}
    place = lambda h: (h["bar"] - 1) * 16 + h["step"]
    snares = {place(h) for h in track["hits"].get("snare", [])}
    alone = [h for h in track["hits"].get("kick", []) if place(h) not in snares and "bright_hz" in h]
    bright = median(h["bright_hz"] for h in alone) if alone else 0
    loud = median(h.get("level_db", 0) for h in alone) if alone else 0
    for drum, found in track["hits"].items():
        for h in found:
            lane = "open hat" if h.get("open") else drum
            if lane not in hits:
                continue
            if drum == "kick" and place(h) in snares and alone and h.get("bright_hz", 0) > BRIGHTER * bright \
                    and h.get("level_db", 0) < loud - 6:      # brighter and far weaker than a kick: not one
                continue                                             # the snare, taken for a kick
            hits[lane].append(h)
    last = max(h["bar"] for found in hits.values() for h in found)
    lanes = {lane: [frozenset(h["step"] for h in found if h["bar"] == b) for b in range(1, last + 1)]
             for lane, found in hits.items() if found}
    phrase = phrase_start(lanes)
    lanes = {lane: clean_lane(bars, phrase) for lane, bars in lanes.items()}
    used = [b for b in range(last) if any(bars[b] for bars in lanes.values())]
    first, end = used[0], used[-1] + 1
    usual = {}
    for lane, found in hits.items():
        by_step = {}
        for h in found:
            if "level_db" in h and not (lane == "hat" and place(h) in snares):
                by_step.setdefault(h["step"], []).append(h["level_db"])
        usual[lane] = {s: median(v) for s, v in by_step.items()}
    clean = {lane: [] for lane in LANES}
    for lane, bars in lanes.items():
        on = sorted({s for b in range(first, end) for s in bars[b]})
        level = dict(usual[lane])
        for s in on:                                                 # only ever heard under a snare: like the next
            if s not in level:
                near = sorted((min((s - t) % 16, (t - s) % 16), v) for t, v in level.items() if t % 2 == s % 2)
                level[s] = near[0][1] if near else 0.0
        top = max((level[s] for s in on), default=0)
        for b in range(first, end):
            clean[lane] += [[(b - first) * 16 + s, 0.0, min(TOP[lane], strength(level[s] - top))]
                            for s in sorted(bars[b])]
    heard = {lane: sorted([place(h) - first * 16, h.get("late", 0.0), h.get("velocity", 100)]
                          for h in found if first < h["bar"] <= end) for lane, found in hits.items()}
    return {"bpm": round(track["bpm"], 2), "bars": end - first, "clean": clean, "heard": heard}


def summary(beat):
    """Where each drum plays, a character a bar: how many hits."""
    out = []
    for lane, found in beat["clean"].items():
        if found:
            count = Counter((at - 1) // 16 for at, _, _ in found)
            out.append(f"  {lane:9}" + "".join(format(min(count[b], 15), "x") if count[b] else "."
                                               for b in range(beat["bars"])))
    return "\n".join(out)


def main():
    args = sys.argv[1:]
    if "--out" not in args or len(args) < 3:
        sys.exit(__doc__)
    out = Path(args[args.index("--out") + 1])
    beats = {}
    for pair in args[:args.index("--out")]:
        number, folder = pair.split("=", 1)
        beats[number] = build(json.loads((Path(folder) / "hits.json").read_text()))
        print(f"beat {number}: {beats[number]['bpm']} bpm, {beats[number]['bars']} bars\n{summary(beats[number])}")
    out.write_text(json.dumps({"name": out.stem, "bars": max(b["bars"] for b in beats.values()), "beats": beats}))


if __name__ == "__main__":
    main()
