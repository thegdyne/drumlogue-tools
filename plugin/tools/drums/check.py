"""Checks the plugin's player on a set, before anyone hears it. Nothing is sent anywhere.
    python3 tools/drums/check.py <folder of the drumlogue tool> <set file> <the Tests program>
1. The setup it sends is the drumlogue tool's own, message for message.
2. Every hit it plays is a hit of the bar it says it is playing, on its step and at its strength, and none is left out.
It also says what each beat offers: each two-bar pattern from sparse to busy, as hits x how often
the track plays it, which of them it plays most, and how many fills."""
import json
import os
import random
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

tool, file, tests = (Path(a).resolve() for a in sys.argv[1:4])
sys.path.insert(0, str(tool))
import drumlogue as d

saved = json.loads(file.read_text())
names = sorted(saved["beats"], key=int)[:8]
groups = (("kick",), ("snare", "layer", "rim"), ("hat", "open hat"))
BAR, STEP = 96000, 6000   # samples, at 120 and 48000


class Pretend:
    def __init__(self):
        self.sent = []

    def send(self, message):
        self.sent.append(tuple(message))


port = Pretend()
box = d.Drumlogue(port)
d.set_up(box, saved["sound"])
setup = [m if len(m) == 3 else (*m, 0) for m in port.sent]

rng = random.Random(1)
rows, fills, asks = [[len(names) // 2, 0, 0] for _ in groups], [1, 1], []
for bar in range(1200):
    for row, lanes in zip(rows, groups):
        if rng.random() < 0.2:
            to = rng.randrange(len(names))
            if any(saved["beats"][names[to]]["clean"].get(lane) for lane in lanes):
                row[0] = to
        if rng.random() < 0.2:
            row[1] = rng.randrange(7)
        if rng.random() < 0.1:
            row[2] = 1 - row[2]
    if rng.random() < 0.1:
        fills[rng.randrange(2)] = rng.randrange(24)
    asks.append(",".join(map(str, [x for r in rows for x in (*r, 50)] + fills + [int(rng.random() < 0.1), int(rng.random() < 0.05)])))

with tempfile.TemporaryDirectory() as folder:
    out = Path(folder) / "sent"
    subprocess.run([tests, "[.drums-file]"], check=True, stdout=subprocess.DEVNULL, env={
        **os.environ, "DRUM_PLAYER_BEATS": str(file), "DRUM_PLAYER_ASKS": " ".join(asks), "DRUM_PLAYER_OUT": str(out)})
    lines = out.read_text().splitlines()

print("\n".join(line for line in lines if line.startswith("beat ")))
sent = [tuple(map(int, line.split()[1:])) for line in lines if line.startswith("sent ")]
wrong = []
if [m[1:] for m in sent if m[0] < 0] != setup * 2:   # it goes out twice after loading
    wrong.append("the setup is not the tool's")
if any(m[1] >> 4 in (0xB, 0xC) for m in sent if m[0] >= 0):
    wrong.append("a kit change or a knob went out while it played")

expected = Counter()
seen = 0
for line in lines:
    if not line.startswith("bar "):
        continue
    seen += 1
    number, *playing, _ = map(int, line.split()[1:])
    for group, lanes in enumerate(groups):
        beat, bar = playing[group * 2:group * 2 + 2]
        if bar < 0:
            continue
        for lane in lanes:
            for at, late, level in saved["beats"][names[beat]]["clean"].get(lane, []):
                if (at - 1) // 16 == bar:
                    when = max(0, round((number * 16 + (at - 1) % 16 + late) * STEP))
                    for drum in d.KIT[lane]:
                        expected[(when, 0x90 | box.channel(drum), box.note(drum), max(8, level))] += 1
got = Counter(m for m in sent if m[0] >= 0 and m[1] >> 4 == 9)
end = len(asks) * BAR - 2 * STEP
if seen != len(asks):
    wrong.append(f"{seen} bars were written down, not {len(asks)}")
near = lambda counter: Counter({k: v for k, v in counter.items() if k[0] < end})
# A sample either way is rounding
left, extra = near(expected), near(got)
for key in list(left):
    for by in (0, -1, 1):
        same = (key[0] + by, *key[1:])
        n = min(left[key], extra[same])
        left[key] -= n
        extra[same] -= n
wrong += [f"missing: bar {k[0] // BAR + 1} {k[1:]}" for k in +left][:10] + [f"not in the track: bar {k[0] // BAR + 1} {k[1:]}" for k in +extra][:10]
print(f"setup: {len(setup)} messages. {sum(got.values())} hits over {len(asks)} bars")
print("\n".join(wrong) if wrong else "ALL FROM THE TRACKS, hit for hit")
sys.exit(bool(wrong))
