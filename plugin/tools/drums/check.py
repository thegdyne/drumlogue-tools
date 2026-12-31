"""Plays a set through the plugin's own player and compares it with the drumlogue tool: the setup message for message, every
beat hit for hit (right through and round again), then all of them with switches and drums out and in. Nothing is sent
anywhere.
    python3 tools/drums/check.py <folder of the drumlogue tool> <set file> <the Tests program>"""
import json
import os
import random
import subprocess
import sys
import tempfile
import time
from pathlib import Path

tool, file, tests = (Path(a).resolve() for a in sys.argv[1:4])
sys.path.insert(0, str(tool))
import drumlogue as d

RATE = 48000
saved = json.loads(file.read_text())
names = sorted(saved["beats"], key=int)[:8]


class Pretend:
    def __init__(self):
        self.sent = []

    def send(self, message):
        self.sent.append(tuple(message))


port = Pretend()
box = d.Drumlogue(port)
d.set_up(box, saved["sound"])
setup = [m if len(m) == 3 else (*m, 0) for m in port.sent]


def differences(asks):
    """asks: (beat, groups out) for each bar."""
    wanted, dropped = iter([a[0] for a in asks]), iter([a[1] for a in asks])
    tools = sorted((max(0, round(at * RATE)), 0x90 | box.channel(drum), box.note(drum), level) for at, drum, level in
                   d.set_events(saved, asks[0][0], time.perf_counter() - 1e6, lambda: next(wanted), lambda: next(dropped),
                                lambda _: None, bars=len(asks)))
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "sent"
        subprocess.run([tests, "[.drums-file]"], check=True, stdout=subprocess.DEVNULL, env={
            **os.environ, "DRUM_PLAYER_BEATS": str(file), "DRUM_PLAYER_OUT": str(out),
            "DRUM_PLAYER_ASKS": " ".join(f"{names.index(beat)}:{gone}" for beat, gone in asks)})
        sent = [tuple(map(int, line.split())) for line in out.read_text().splitlines()]
    wrong = []
    before = [m[1:] for m in sent if m[0] < 0]
    if before != setup * 2:  # it goes out twice after loading
        wrong.append(f"the setup differs: {len(before)} messages, not {2 * len(setup)}")
    if any(m[1] >> 4 in (0xB, 0xC) for m in sent if m[0] >= 0):
        wrong.append("a kit change or a knob went out while it played")
    by = {}
    for at, *what in (m for m in sent if m[1] >> 4 == 9 and m[0] >= 0):
        by.setdefault(tuple(what), []).append(at)
    bpm = saved["beats"][asks[0][0]]["bpm"]
    end, step, worst = round(len(asks) * 240 / bpm * RATE), 15 / bpm * RATE, 0
    for at, *what in tools:
        if at >= end - 1:   # late for the last bar, so after the plugin was stopped
            continue
        near = by.get(tuple(what), [])
        best = min(near, key=lambda x: abs(x - at), default=None)
        if best is None or abs(best - at) > 2:
            wrong.append(f"missing: {at / RATE:.4f} s {what}")
            continue
        near.remove(best)
        worst = max(worst, abs(best - at))
    # Near the end are the early hits of a bar that the tool wasn't asked for
    wrong += [f"not in the tool's: {at / RATE:.4f} s {what}" for what, ats in by.items() for at in ats if at < end - 2 * step]
    return len(tools), worst, wrong


same = True
rng = random.Random(1)
runs = [(f"beat {n}", [(n, 0)] * (2 * saved["beats"][n]["bars"] + 3)) for n in names]
for first in names:
    beat, gone, asks = first, 0, []
    for bar in range(150):
        if bar and rng.random() < 0.2:
            beat = rng.choice(names)
        if rng.random() < 0.25:
            gone ^= rng.choice((1, 2, 4))
        asks.append((beat, gone))
    runs.append((f"from {first}, switching and dropping", asks))
print(f"setup: {len(setup)} messages")
for what, asks in runs:
    count, worst, wrong = differences(asks)
    print(f"{what}: {count} hits over {len(asks)} bars, at most {worst} samples apart: {'the same' if not wrong else 'DIFFERENT'}")
    print("".join(f"    {w}\n" for w in wrong[:10]), end="")
    same = same and not wrong
print("THE SAME, hit for hit" if same else "NOT THE SAME")
sys.exit(not same)
