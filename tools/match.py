"""Turns each drum's knobs until a single hit of it measures as near as it can to a real hit of the record.

usage: python3 tools/match.py <numbers from capture.py> --kit A08 --out <settings.json> [--like <versions.json>]

Attack, body and tail are scored apart, each in dB, 0 being the same. --like is a file for `compare` to take the
beat and the other versions from; the match is added to a copy of it as version "close".
"""
import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE)]
import drumlogue as d
import fine
import hear

VELOCITY = 100                        # leaves room above for accents
DRUMS = {"kick": "BD", "snare": "SD", "hat": "CH"}
HEARD = {"kick": (0, 5000), "snare": (150, 20000), "hat": (2000, 20000)}  # outside these, another drum is in the way
SHARP = {"kick": ("all",), "snare": ("all", "high"), "hat": ("all",)}
KNOBS = {"BD": ["attack", "decay", "sweep", "sweep_time", "tune", "drive"],
         "SD": ["snappy_level", "tone", "snappy_decay", "decay", "tune"], "CH": ["tune", "decay", "attack"]}
ROOM = {"reverb_send": (40, 80, 127), "time": (0, 32, 64)}
DRY = {"reverb_send": 0, "delay_send": 0}


def typical(hits):
    """The one real hit most like the others of the first five."""
    clear = sorted((h["clear s"] for h in hits[:5]), reverse=True)
    five = [h for h in hits[:5] if h["clear s"] >= min(0.2, clear[1])]   # one cut short has no tail to hear
    shape = [np.array(h["whole record"]["attack dB"] + h["drums apart"]["body dB"]) for h in five]
    middle = np.median(shape, 0)
    return five[int(np.argmin([np.abs(s - middle).mean() for s in shape]))]


def target(hit):
    """Attacks are read from the whole record, as separating softens them; body and tail from the drums apart."""
    whole, apart = hit["whole record"], hit["drums apart"]
    return {"attack dB": whole["attack dB"], "attack": whole["attack"], "body dB": apart["body dB"],
            "tail dB": apart["tail dB"], "splash": apart["splash"], "bands Hz": whole["bands Hz"]}


def score(lane, want, got):
    """(attack, body, tail or None, all three), and how many dB ours needs adding."""
    low, high = HEARD[lane]
    keep = np.array([low <= f <= high for f in want["bands Hz"]])
    parts = {k: (np.array(want[k])[keep], np.array(got[k])[keep]) for k in ("attack dB", "body dB", "tail dB")}
    top = max(parts["attack dB"][0].max(), parts["body dB"][0].max())
    weigh = lambda w: np.clip((w - (top - 36)) / 36, 0, 1)
    both = [np.concatenate([parts["attack dB"][i], parts["body dB"][i]]) for i in (0, 1)]
    loud = both[0] > top - 20
    gain = float(np.median((both[0] - both[1])[loud]))

    def apart(name):
        w, g = parts[name]
        weight = weigh(w)
        if weight.sum() < 0.5:
            return None
        diff = np.clip(np.maximum(w, top - 36) - np.maximum(g + gain, top - 36), -24, 24)
        return float(np.sqrt((weight * diff ** 2).sum() / weight.sum()))

    attack, body, tail = apart("attack dB"), apart("body dB"), apart("tail dB")
    rises = [abs(np.log2((got["attack"][b]["rise ms"] + 0.3) / (want["attack"][b]["rise ms"] + 0.3)))
             for b in SHARP[lane] if b in want["attack"] and b in got["attack"]]
    stands = [abs(got["attack"][b]["stands out"] - want["attack"][b]["stands out"])
              for b in SHARP[lane] if b in want["attack"] and b in got["attack"]]
    attack += 1.5 * float(np.mean(rises)) + 0.25 * float(np.mean(stands))
    if lane == "snare" and tail is not None and want["splash"]["rings s"] and got["splash"]["rings s"]:
        tail += 3 * abs(float(np.log2(got["splash"]["rings s"] / want["splash"]["rings s"])))
    three = [x for x in (attack, body, tail) if x is not None]
    return (attack, body, tail, float(np.mean(three))), gain


class Machine:
    def __init__(self, kit):
        self.box = d.Drumlogue(d.RealPort())
        self.ears = hear.Ears()
        self.stream = self.ears.stream()
        self.stream.start()
        self.kit, self.seen = d.program(kit), {}

    def hit(self, part, knobs, length):
        key = json.dumps([part, knobs, length], sort_keys=True)
        if key not in self.seen:
            self.box.load(self.kit)
            time.sleep(0.3)
            for knob, value in {**DRY, **knobs}.items():
                if knob == "time":
                    self.box.turn("FX", "reverb1", value)
                else:
                    self.box.turn(part, knob, value)
            time.sleep(0.05)
            y = self.ears.hit(self.stream, lambda: self.box.on(part, VELOCITY), lambda: self.box.off(part), d.SHORT)
            y = y - np.median(y)
            rough = int(np.argmax(np.abs(y) > 0.05 * np.abs(y).max()))
            y = np.concatenate([np.zeros(hear.RATE // 5), y, np.zeros(hear.RATE)])
            at = fine.onset(y, hear.RATE, rough + hear.RATE // 5)
            self.seen[key] = fine.measure(y, hear.RATE, at, length)
        return self.seen[key]


def search(machine, lane, want, length, starts):
    part = DRUMS[lane]
    mark = lambda knobs: score(lane, want, machine.hit(part, knobs, length))[0][3]
    best = min(starts, key=mark)
    low = mark(best)
    for steps in ((0, 32, 64, 96, 127), (-16, 16), (-8, 8)):
        for knob in KNOBS[part]:
            tries = steps if len(steps) > 2 else [max(0, min(127, best.get(knob, 64) + s)) for s in steps]
            for value in tries:
                trial = {**best, knob: value}
                if (got := mark(trial)) < low - 0.15:
                    best, low = trial, got
        print(f"  {lane} {steps}: {low:.2f} {best}", flush=True)
    for send in ROOM["reverb_send"]:                  # the machine's own room, only if it truly helps
        for size in ROOM["time"]:
            trial = {**best, "reverb_send": send, "time": size}
            if lane == "snare" and (got := mark(trial)) < low - 0.3:
                best, low = trial, got
    return best


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("numbers", type=Path)
    a.add_argument("--kit", required=True)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--like", type=Path)
    a.add_argument("--only", nargs="+", choices=list(DRUMS), help="match these again, keep the rest of --out")
    a = a.parse_args()
    heard = json.loads(a.numbers.read_text())["drums"]
    machine = Machine(a.kit)
    found = json.loads(a.out.read_text())["drums"] if a.only else {}
    for lane, part in DRUMS.items():
        if a.only and lane not in a.only:
            continue
        hit = typical(heard[lane])
        want, length = target(hit), min(hit["clear s"], 0.45)
        starts = [{}]
        if a.like:
            before = json.loads(a.like.read_text())["versions"].get("2", {}).get("knobs", {}).get(part, {})
            starts.append({k: v for k, v in before.items() if k in KNOBS[part]})
        knobs = search(machine, lane, want, length, starts)
        marks = {}
        for name, k in (("kit as it is", {}), ("matched", knobs)):
            (att, body, tail, total), gain = score(lane, want, machine.hit(part, k, length))
            marks[name] = {"attack": round(att, 2), "body": round(body, 2),
                           "tail": None if tail is None else round(tail, 2), "all": round(total, 2)}
        got = machine.hit(part, knobs, length)
        found[part] = {"knobs": knobs, "scores": marks,
                       "level dB": [want["attack"]["all"]["level"], got["attack"]["all"]["level"]],
                       "rise ms": [want["attack"]["all"]["rise ms"], got["attack"]["all"]["rise ms"]],
                       "rings s": [want["splash"]["rings s"], got["splash"]["rings s"]],
                       "hit used": {"bar": hit["bar"] + 1, "step": hit["step"]}}
        print(lane, json.dumps(found[part]), flush=True)
    for lane, part in DRUMS.items():                    # one kept from before may not have its levels yet
        if "level dB" not in found[part]:
            hit = typical(heard[lane])
            want, length = target(hit), min(hit["clear s"], 0.45)
            got = machine.hit(part, found[part]["knobs"], length)
            found[part]["level dB"] = [want["attack"]["all"]["level"], got["attack"]["all"]["level"]]
    # the drum needing the most stays full, and the others come down, so they stand as in the record
    most = max(want - got for want, got in (f["level dB"] for f in found.values()))
    machine.box.load(machine.kit)
    machine.box.quiet()
    knobs = {}
    for part, f in found.items():
        send = f["knobs"].get("reverb_send", 0)
        knobs[part] = {k: v for k, v in {**DRY, **f["knobs"]}.items() if k != "time"}
        knobs[part]["reverb_send"] = send
        knobs[part]["level"] = max(1, round(127 * 10 ** ((f["level dB"][0] - f["level dB"][1] - most) / 40)))
    if time_of := [f["knobs"]["time"] for f in found.values() if "time" in f["knobs"]]:
        knobs["FX"] = {"reverb1": time_of[0]}
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps({"kit": a.kit.upper(), "velocity": VELOCITY, "knobs": knobs, "drums": found}, indent=1))
    if a.like:
        saved = json.loads(a.like.read_text())
        saved["versions"]["close"] = {"kit": a.kit.upper(), "velocity": VELOCITY, "knobs": knobs,
                                      "master": saved["versions"].get("2", {}).get("master", 100)}
        a.out.with_name(a.out.stem + "-versions.json").write_text(json.dumps(saved))
    print(f"Saved to {a.out}", flush=True)


if __name__ == "__main__":
    main()
