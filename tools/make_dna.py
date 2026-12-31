"""Makes a DNA file from a folder of measured grooves. Rhythm only: no titles, artists or times go in.

usage: python3 tools/make_dna.py <grooves folder> <name> dna/private/<file>.json

Beats in dna/private/ stay out of git.

Each beat has a tempo and two versions of its hits, as [step, late, level]:
  step   1 to 128, over 8 bars of 16
  late   part of a step after the grid; less than 0 is early
  level  1 to 127
heard  is every hit as measured.
clean  takes out what is really the snare: a "kick" on a snare that is much brighter than the beat's
       other kicks, and the extra loudness of a hat that lands on a snare.
"""
import json
import re
import sys
from pathlib import Path
from statistics import median

BRIGHTER = 1.5


def convert(measured):
    hits = measured["hits"]
    place = lambda h: (h["bar"] - 1) * 16 + h["step"]
    snares = {place(h) for h in hits["snare"]}
    alone = [h["bright_hz"] for h in hits["kick"] if place(h) not in snares]
    usual = median(alone) if alone else None
    by_step = {}
    for h in hits["hat"]:
        if place(h) not in snares:
            by_step.setdefault(h["step"], []).append(h["velocity"])
    ceiling = max((median(v) for v in by_step.values()), default=127)
    heard = {"kick": [], "snare": [], "hat": [], "open hat": []}
    clean = {lane: [] for lane in heard}
    for drum, found in hits.items():
        for h in found:
            lane = "open hat" if h.get("open") else drum
            hit = [place(h), h["late"], h["velocity"]]
            heard[lane].append(hit)
            on_snare = place(h) in snares
            if drum == "kick" and on_snare and usual and h["bright_hz"] > BRIGHTER * usual:
                continue
            if drum == "hat" and on_snare:
                hit = [hit[0], hit[1], round(min(hit[2], ceiling))]
            clean[lane].append(hit)
    for version in (heard, clean):
        for lane in version.values():
            lane.sort()
    return {"bpm": round(measured["bpm"], 2), "clean": clean, "heard": heard}


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    beats = {}
    for path in sorted(Path(sys.argv[1]).glob("*.json")):
        number = str(int(re.match(r"\d+", path.name).group()))
        beats[number] = convert(json.loads(path.read_text()))
    rows = ",\n".join(f'    "{n}": {json.dumps(b, separators=(",", ":"))}' for n, b in beats.items())
    Path(sys.argv[3]).write_text(f'{{\n  "name": {json.dumps(sys.argv[2])},\n  "bars": 8,\n  "beats": {{\n{rows}\n  }}\n}}\n')
    print(f"{len(beats)} beats in {sys.argv[3]}")


if __name__ == "__main__":
    main()
