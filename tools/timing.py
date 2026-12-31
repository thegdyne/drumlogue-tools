"""How late and how steady the drumlogue is, heard on the M6. About three minutes, with the closed hat on kit D13.

    ~/.venvs/midi/bin/python tools/timing.py
"""
import sys
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent.parent))
import drumlogue as d
import hear

PROBE = "CH"


def record(box, send_at, ticks=None):
    """Records while calling each (seconds, function). Returns the sound, where in it each call was made (in
    seconds, by the computer's clock) and how late each call was.
    With ticks, the player's clock runs too."""
    blocks, began, dropped = [], [], []

    def got(data, frames, info, status):
        if status:
            dropped.append(status)
        if not began:
            began.append(info.inputBufferAdcTime)
        blocks.append(data[:, hear.INPUT - 1].copy())

    ears = hear.Ears()
    with ears.sd.InputStream(samplerate=hear.RATE, device=ears.device, channels=hear.INPUT, dtype="float32",
                             callback=got) as stream:
        time.sleep(0.5)
        start, sent = time.perf_counter() + (0.6 if ticks else 0.1), []
        clock = d.Clock(ticks, 126, start) if ticks else None
        for at, call in send_at:
            clock.until(at) if clock else d.wait_until(start + at)
            sent.append((stream.time, time.perf_counter() - start - at))
            call()
        if clock:
            clock.stop()
        time.sleep(0.5)
    if dropped:
        sys.exit("The recording dropped samples. Run it again with less else running.")
    return np.concatenate(blocks), np.array([s for s, _ in sent]) - began[0], np.array([late for _, late in sent])


def onsets(y, sent, window=0.08, before=0.02):
    """Seconds from each send to the first sample over a fifth of that hit's own top. NaN if it isn't there."""
    y = y - np.median(y)
    found = []
    for at in sent:
        piece = np.abs(y[int((at - before) * hear.RATE):int((at + window) * hear.RATE)])
        top = piece.max() if len(piece) else 0
        found.append(np.argmax(piece > 0.2 * top) / hear.RATE - before if hear.db(top) > -55 else np.nan)
    return np.array(found)


def say(name, late, sent):
    """The sound card's clock and the computer's run at slightly different speeds. That shows as a straight
    line through the lateness, which is taken away: what is left is the spread."""
    heard = ~np.isnan(late)
    ms, at = 1000 * late[heard], sent[heard]
    slope, start = np.polyfit(at, ms, 1)
    left = ms - (slope * at + start)
    middle = slope * np.median(at) + start + np.median(left)
    print(f"{name}: {len(ms)} of {len(late)} heard. About {middle:.1f} ms late (drift {1000 * slope:+.0f} ppm taken "
          f"away). Spread: sd {left.std():.2f}, 1% to 99% {np.percentile(left, 1):+.2f} to "
          f"{np.percentile(left, 99):+.2f}, worst {np.abs(left).max():.2f}", flush=True)
    return left


def hit(box, names):
    def on():
        for name in names:
            box.on(name, 127)

    def off():
        for name in names:
            box.off(name)
    return on, off


def run(box, names, count, gap, ticks=None):
    on, off = hit(box, names)
    plan = [step for n in range(count) for step in ((n * gap, on), (n * gap + 0.05, off))]
    y, sent, late = record(box, plan, ticks)
    return y, sent[::2], late[::2]


def main():
    box = d.Drumlogue(d.RealPort())
    others = [n for n in d.DRUMS if n != PROBE]
    try:
        box.load(d.program("D13"))
        time.sleep(d.LOADING)
        y, sent, late = run(box, [PROBE], 200, 0.25)
        hear.keep(y, "timing", "200")
        left = say("200 closed hats, message to sound", onsets(y, sent), sent)
        print("  how many in each half millisecond:", np.histogram(left, np.arange(-4, 4.5, 0.5))[0].tolist())
        print(f"  our own lateness in sending: worst {1000 * late.max():.2f} ms", flush=True)
        y, sent, late = run(box, [PROBE], 200, 0.25, d.ClockPort())
        hear.keep(y, "timing", "200-with-clock")
        say("the same with the clock going", onsets(y, sent), sent)
        print(f"  our own lateness in sending: worst {1000 * late.max():.2f} ms", flush=True)
        for name in others:
            box.turn(name, "level", 0)
        for what, order in (("closed hat sent first of 11", [PROBE] + others),
                            ("closed hat sent last of 11", others + [PROBE])):
            y, sent, _ = run(box, order, 100, 0.25)
            hear.keep(y, "timing", what.replace(" ", "-"))
            say(what, onsets(y, sent), sent)
        box.load(d.program("D13"))  # the levels back
        time.sleep(d.LOADING)
        y, sent, _ = run(box, d.DRUMS, 20, 1.0)
        hear.keep(y, "timing", "all-11")
        say("all 11 together, first sound of the lot", onsets(y, sent), sent)
        print(f"  loudest {hear.db(np.abs(y).max()):.1f} dBFS")
    finally:
        box.quiet()


if __name__ == "__main__":
    main()
