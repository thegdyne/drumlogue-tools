"""Records the player's MIDI clock and says whether it is right. Start it, then play; it ends at Stop.

    ~/.venvs/midi/bin/python tools/ticks.py [name]

Times are the ones the MIDI system stamped on each message. The take is kept in drumlogue-sounds/ticks/.
"""
import json
import sys
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent.parent))
import drumlogue as d
import hear


def record(patience=120):
    """(seconds, message) from the lead-in's first tick to Stop."""
    import rtmidi
    port = rtmidi.MidiIn()
    port.ignore_types(timing=False)
    waited = time.monotonic() + patience
    while not (found := [i for i, n in enumerate(port.get_ports()) if d.CLOCK in n]):
        if time.monotonic() > waited:
            sys.exit(f"No port called {d.CLOCK}. Start the player.")
        time.sleep(0.05)
    got, at = [], [0.0]

    def hear_one(event, _):
        message, since = event
        at[0] += since
        got.append((at[0], message))

    port.set_callback(hear_one)
    port.open_port(found[0])
    last, when = 0, time.monotonic()
    while not (got and got[-1][1][0] == 0xFC):
        time.sleep(0.1)
        if len(got) != last:
            last, when = len(got), time.monotonic()
        elif time.monotonic() - when > (patience if not got else 3):
            break
    port.close_port()
    return got


def report(got, say=print):
    kinds = [m[0] for _, m in got]
    if 0xFA not in kinds:
        return say("No Start heard.") or False
    start = kinds.index(0xFA)
    lead = kinds[:start].count(0xF8)
    ticks = np.array([t for t, m in got[start:] if m[0] == 0xF8])
    gaps = np.diff(ticks)
    good = lead == 24 and kinds[-1] == 0xFC
    say(f"{lead} ticks before Start, {len(ticks)} after it ({len(ticks) / 96:.3f} bars), "
        f"{'Stop at the end' if kinds[-1] == 0xFC else 'NO STOP'}")

    # Runs of one tempo, from the gaps: each is measured against its own straight line
    runs, first = [], 0
    for i in range(1, len(gaps)):
        if i - first >= 8 and abs(gaps[i] / np.median(gaps[first:i]) - 1) > 0.01 \
                and i + 8 < len(gaps) and abs(np.median(gaps[i:i + 8]) / np.median(gaps[first:i]) - 1) > 0.01:
            runs.append((first, i))
            first = i
    runs.append((first, len(gaps)))
    for a, z in runs:
        n = np.arange(a, z + 1)
        each, zero = np.polyfit(n, ticks[a:z + 1], 1)
        off = 1000 * (ticks[a:z + 1] - (zero + each * n))
        say(f"  ticks {a} to {z}: {60 / each / 24:.3f} BPM, off the line sd {off.std():.3f} ms, "
            f"worst {np.abs(off).max():.3f} ms, longest gap {1000 * gaps[a:z].max():.2f} of {1000 * each:.2f} ms")
        missed = int((gaps[a:z] > 1.5 * each).sum())
        if missed:
            say(f"  {missed} GAPS where a tick is missing")
            good = False

    seen, wrong, places = 0, [], 0
    for _, m in got[start:]:
        if m[0] == 0xF8:
            seen += 1
        elif m[0] == 0xF2:
            places += 1
            if (m[1] + 128 * m[2]) != seen // 6 % 16384 or seen % 96:
                wrong.append((seen, m[1] + 128 * m[2]))
    due = max(0, (len(ticks) - 1) // 96)
    say(f"{places} Song Positions, {due} due, {len(wrong)} wrong {wrong[:4]}")
    return good and not wrong and places == due


def main():
    got = record()
    if not got:
        sys.exit("Nothing came.")
    name = sys.argv[1] if len(sys.argv) > 1 else time.strftime("%H%M%S")
    path = hear.SOUNDS / "ticks" / f"{name}.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(got))
    print("All good" if report(got) else "NOT RIGHT")


if __name__ == "__main__":
    main()
