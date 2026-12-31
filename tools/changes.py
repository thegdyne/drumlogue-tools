"""What program changes and CC do while things are playing, heard on the M6. About three minutes.

    ~/.venvs/midi/bin/python tools/changes.py

The two kits A01 and D13 are told apart by the closed hat, which is 14 dB louder on D13.
"""
import random
import sys
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent
sys.path[:0] = [str(HERE.parent), str(HERE)]
import drumlogue as d
import hear
import timing

QUIET_KIT, LOUD_KIT = d.program("A01"), d.program("D13")
BETWEEN = -23.5  # dBFS: a closed hat over this is D13's


def note(box, name="CH"):
    return lambda: box.on(name, 127), lambda: box.off(name)


def change(box, program):
    return lambda: box.port.send([0xC0 | (box.first - 1), program])


def peaks(y, at, window=0.05):
    y = y - np.median(y)
    return np.array([hear.db(np.abs(y[int((a - 0.02) * hear.RATE):int((a + window) * hear.RATE)]).max()) for a in at])


def how_soon(box):
    """A change, then a hit so long after. Does the hit come, and from which kit?"""
    print("A kit change, then a closed hat this long after it:")
    for gap in (0, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1):
        plan, wanted, kit = [], [], QUIET_KIT
        box.load(kit)
        time.sleep(d.LOADING)
        for n in range(10):
            kit = LOUD_KIT if kit == QUIET_KIT else QUIET_KIT
            at = n * 0.5 + 0.2
            on, off = note(box)
            plan += [(at - gap, change(box, kit)), (at, on), (at + 0.05, off)]
            wanted.append(kit == LOUD_KIT)
        y, sent, _ = timing.record(box, plan)
        hits = sent[1::3]
        heard = peaks(y, hits) > -55
        new = (peaks(y, hits) > BETWEEN) == np.array(wanted)
        late = 1000 * timing.onsets(y, hits)
        print(f"  {1000 * gap:5.0f} ms: heard {heard.sum()} of 10, from the new kit {(heard & new).sum()}, "
              f"late {np.nanmedian(late):.1f} ms (most {np.nanmax(late):.1f})", flush=True)


def envelope_in(y, start, a, b):
    piece = y[int((start + a) * hear.RATE):int((start + b) * hear.RATE)]
    return hear.db(np.sqrt(np.mean((piece - np.median(y)) ** 2)))


def tails(box):
    """One long sound, left alone or with a change of kit 0.3 s into it."""
    windows = ((0.05, 0.25), (0.35, 0.6), (0.6, 1.2), (1.2, 2.5))
    print("A ringing sound, and a change 0.3 s into it. Loudness in dB, over seconds "
          + ", ".join(f"{a}-{b}" for a, b in windows))
    for program, part in (("A06", "HT"), ("D07", "SD"), ("A07", "SP2")):
        for what, to in (("left alone", None), ("to A01", "A01"), ("to D13", "D13"), ("the same again", program)):
            box.load(d.program(program))
            time.sleep(3)
            on, off = note(box, part)
            plan = [(0.0, on), (0.05, off)]
            if to:
                plan.append((0.3, change(box, d.program(to))))
            plan.append((2.6, lambda: None))
            y, sent, _ = timing.record(box, plan)
            hear.keep(y, "changes", f"tail-{program}-{part}-{what.replace(' ', '-')}")
            print(f"  {program} {part:3} {what:15}" + "".join(f"{envelope_in(y, sent[0], a, b):8.1f}" for a, b in windows),
                  flush=True)


def how_often(box, lead=0.015):
    """A closed hat on every step at 126, the kit changing each bar, beat or step, 5 ms before the hit."""
    step = 60 / 126 / 4
    print(f"A closed hat on every 16th at 126, the kit changing {1000 * lead:.0f} ms before:")
    for what, every in (("never", 0), ("each bar", 16), ("each beat", 4), ("each step", 1)):
        box.load(LOUD_KIT)
        time.sleep(d.LOADING)
        plan, wanted, which, kit = [], [], [], LOUD_KIT
        on, off = note(box)
        for n in range(64):
            at = n * step + 0.2
            if every and n % every == 0:
                kit = QUIET_KIT if kit == LOUD_KIT else LOUD_KIT
                plan.append((at - lead, change(box, kit)))
            which.append(len(plan))
            plan += [(at, on), (at + 0.05, off)]
            wanted.append(kit == LOUD_KIT)
        y, sent, _ = timing.record(box, plan)
        hear.keep(y, "changes", what.replace(" ", "-"))
        hits = sent[which]
        heard = peaks(y, hits) > -55
        right = (peaks(y, hits) > BETWEEN) == np.array(wanted)
        print(f"  {what:9}: heard {heard.sum()} of 64, the kit asked for {(heard & right).sum()}.", end=" ")
        timing.say("Timing", timing.onsets(y, hits), hits)


def many_knobs(box):
    """So many CC messages just before a hit, the numbers mixed through one take so that they can be compared."""
    counts = (0, 16, 64, 256)
    order = [c for c in counts for _ in range(40)]
    random.Random(1).shuffle(order)
    box.load(LOUD_KIT)
    time.sleep(d.LOADING)
    others = [n for n in d.DRUMS if n not in ("CH", "OH")]
    took = []

    def flood(count):
        def send():
            began = time.perf_counter()
            for i in range(count):
                box.turn(others[i % len(others)], "pan", 64)
            took.append((count, time.perf_counter() - began))
            on()
        return send

    on, off = note(box)
    plan = [step for n, c in enumerate(order) for step in ((n * 0.25, flood(c)), (n * 0.25 + 0.06, off))]
    y, sent, _ = timing.record(box, plan)
    hits = sent[::2]
    late = 1000 * timing.onsets(y, hits)
    slope, start = np.polyfit(hits[~np.isnan(late)], late[~np.isnan(late)], 1)
    left = late - slope * hits - start
    usual = np.nanmedian(left[np.array(order) == 0])
    print("Knob messages sent just before a closed hat, and how much later that made it:")
    for c in counts:
        mine = left[np.array(order) == c]
        print(f"  {c:4}: heard {np.sum(~np.isnan(mine))} of 40, later by {np.nanmedian(mine) - usual:+.2f} ms "
              f"(most {np.nanmax(mine) - usual:+.2f}), sending took {1000 * np.median([t for n, t in took if n == c]):.2f} ms")
    # Does a knob turned just before a hit reach that hit?
    plan, wanted = [], []
    for n in range(20):
        value = 40 if n % 2 == 0 else 127
        at = n * 0.25 + 0.2
        plan += [(at, lambda v=value: (box.turn("CH", "level", v), on())), (at + 0.06, off)]
        wanted.append(value == 127)
    y, sent, _ = timing.record(box, plan)
    got = peaks(y, sent[::2])
    print(f"  CH level turned just before each hit: {np.sum((got > np.median(got)) == np.array(wanted))} of 20 "
          f"took it on that hit ({got[::2].mean():.1f} and {got[1::2].mean():.1f} dB)")


def same_again(box):
    """Are turned knobs put back by loading the program that is already loaded, or only by going elsewhere first?"""
    box.load(LOUD_KIT)
    time.sleep(d.LOADING)

    def hat():
        on, off = note(box)
        y, sent, _ = timing.record(box, [(0.0, on), (0.05, off)])
        return peaks(y, sent[:1])[0]

    was = hat()
    box.turn("CH", "level", 40)
    turned = hat()
    box.load(LOUD_KIT)
    time.sleep(d.LOADING)
    again = hat()
    box.load(QUIET_KIT)
    time.sleep(d.LOADING)
    box.load(LOUD_KIT)
    time.sleep(d.LOADING)
    print(f"CH on D13 {was:.1f} dB, turned down {turned:.1f}, the same program loaded again {again:.1f}, "
          f"after going to A01 and back {hat():.1f}")


def main():
    box = d.Drumlogue(d.RealPort())
    try:
        how_soon(box)
        tails(box)
        how_often(box)
        many_knobs(box)
        same_again(box)
    finally:
        box.load(LOUD_KIT)
        box.quiet()


if __name__ == "__main__":
    main()
