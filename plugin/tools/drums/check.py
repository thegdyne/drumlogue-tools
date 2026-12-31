"""Plays beat 9 of a set through the plugin's own player and compares it with the drumlogue tool, hit for hit, and the
setup message for message. Nothing is sent anywhere.
    python3 tools/drums/check.py <folder of the drumlogue tool> <set file> <the Tests program>"""
import json
import os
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
beat = saved["beats"]["9"]
bars = 2 * beat["bars"] + 3   # right through, and round again


class Pretend:
    def __init__(self):
        self.sent = []

    def send(self, message):
        self.sent.append(tuple(message))


port = Pretend()
box = d.Drumlogue(port)
d.set_up(box, saved["sound"])
setup = [m if len(m) == 3 else (*m, 0) for m in port.sent]
hits = sorted((max(0, round(at * RATE)), 0x90 | box.channel(drum), box.note(drum), level) for at, drum, level in
              d.set_events(saved, "9", time.perf_counter() - 1e6, lambda: "9", lambda: 0, lambda _: None, bars=bars))

with tempfile.TemporaryDirectory() as folder:
    out = Path(folder) / "sent"
    subprocess.run([tests, "[.drums-file]"], check=True, stdout=subprocess.DEVNULL, env={
        **os.environ, "DRUM_PLAYER_BEATS": str(file), "DRUM_PLAYER_BARS": str(bars), "DRUM_PLAYER_OUT": str(out)})
    sent = [tuple(map(int, line.split())) for line in out.read_text().splitlines()]

wrong = []
before = [m[1:] for m in sent if m[0] < 0]
if before != setup * 2:   # it goes out twice after loading
    wrong.append(f"the setup differs: {len(before)} messages, not {2 * len(setup)}")
if any(m[1] >> 4 in (0xB, 0xC) for m in sent if m[0] >= 0):
    wrong.append("a kit change or a knob went out while it played")
ours = [m for m in sent if m[1] >> 4 == 9]
# The next bar's early hits come before the end: the tool stops short of them.
end = round(bars * 240 / beat["bpm"] * RATE)
left = list(ours)
worst = 0
by = {}
for m in left:
    by.setdefault(m[1:], []).append(m[0])
for at, *what in hits:
    near = by.get(tuple(what), [])
    best = min(near, key=lambda x: abs(x - at), default=None)
    if at >= end - 1:
        continue
    if best is None or abs(best - at) > 2:
        wrong.append(f"missing: {at / RATE:.4f} s {what}")
        continue
    near.remove(best)
    worst = max(worst, abs(best - at))
step = 60 / beat["bpm"] / 4 * RATE
wrong += [f"not in the tool's: {at / RATE:.4f} s {what}" for what, ats in by.items() for at in ats if at < end - 2 * step]
print(f"{len(hits)} hits over {bars} bars, {len(setup)} setup messages, at most {worst} samples apart")
print("\n".join(wrong[:20]) if wrong else "THE SAME, hit for hit")
sys.exit(bool(wrong))
