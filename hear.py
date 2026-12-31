"""Records the drumlogue on the M6 and measures what came back."""
import json
import sys
import time
from pathlib import Path

import numpy as np

RATE = 48000
INTERFACE, INPUT = "M6", 5
SOUNDS = Path.home() / "Downloads" / "drumlogue-sounds"
AUDIBLE = -70  # dBFS over 10 ms: under this a hit wasn't heard
FALL = 40      # dB under its own loudest where a sound counts as over
HUSH = -72     # dBFS: nothing counts as sounding under this. The floor is near -90, with blips
GAP = 0.15     # seconds under the line that end a sound
LONGEST = 6.0  # seconds recorded of one hit, at most
LEVELS = (30, 80, 127)
FIRST = ("BD", "SD", "CH")  # measured first, to see that there is something to hear
FILE = Path(__file__).parent / "docs" / "kits.json"


def db(x):
    return float(20 * np.log10(max(float(x), 1e-9)))


class Ears:
    def __init__(self):
        try:
            import sounddevice
        except ImportError:
            sys.exit("sounddevice is missing. Start this with ./drumlogue, which sets it up.")
        self.sd = sounddevice
        found = [i for i, d in enumerate(sounddevice.query_devices())
                 if d["name"].strip() == INTERFACE and d["max_input_channels"] >= INPUT]
        if not found:
            sys.exit(f"I can't find the {INTERFACE}, so I can't hear. Is it on and plugged in?")
        self.device = found[0]

    def stream(self):
        return self.sd.InputStream(samplerate=RATE, device=self.device, channels=INPUT, dtype="float32")

    def hit(self, stream, on, off, held):
        """Records one hit on an open stream, until it has died away."""
        stale = stream.read_available
        if stale:
            stream.read(stale)
        taken = []

        def read(seconds):
            data, _ = stream.read(int(seconds * RATE))
            taken.append(data[:, INPUT - 1].copy())
            return taken[-1]

        read(0.1)
        on()
        read(held)
        off()
        top, quiet, heard = 0.0, 0.0, 0.1 + held
        while heard < LONGEST:
            block = read(0.01)
            heard += 0.01
            now = float(np.sqrt(np.mean((block - np.median(block)) ** 2)))
            top = max(top, now)
            quiet = quiet + 0.01 if now < max(top * 10 ** (-FALL / 20), 10 ** (HUSH / 20)) else 0.0
            if quiet >= 2 * GAP and heard > 0.6:
                break
        return np.concatenate(taken)

    def listen(self, seconds, play):
        """Records for this long, calling play() once recording has begun."""
        y = self.sd.rec(int(seconds * RATE), RATE, device=self.device, mapping=[INPUT], dtype="float32")
        try:
            play()
            self.sd.wait()
        finally:
            self.sd.stop()
        if not y.any():
            sys.exit("Nothing at all came from the M6, not even hiss. Is this terminal allowed the microphone?")
        return y[:, 0].copy()


def envelope(y, window=0.005):
    n = int(window * RATE)
    return np.sqrt(np.convolve(np.asarray(y, float) ** 2, np.ones(n) / n, mode="same"))


def measure(y):
    """How loud (dB), how bright (Hz, and the share above 6 kHz) and how long (seconds) one hit is."""
    y = np.asarray(y, float)
    y = y - np.median(y)
    top = float(np.abs(y).max())
    env = envelope(y, 0.01)
    found = {"peak": round(db(top), 1), "clipped": bool(top >= 0.99), "heard": db(env.max()) > AUDIBLE}
    if not found["heard"]:
        return found
    line = max(env.max() * 10 ** (-FALL / 20), 10 ** (HUSH / 20))
    loudest = int(env.argmax())
    above = np.nonzero(env > line)[0]
    start = int(above[0])
    later = above[above >= loudest]
    breaks = np.nonzero(np.diff(later) > GAP * RATE)[0]
    end = int(later[breaks[0]] if len(breaks) else later[-1]) + 1
    hit = y[start:max(end, start + 480)]
    n = max(len(hit), 8192)
    power = np.abs(np.fft.rfft(hit, n)) ** 2
    hz = np.fft.rfftfreq(n, 1 / RATE)
    power[hz < 20] = 0
    found.update(loud=round(db(envelope(y, 0.05).max()), 1),
                 bright=int(round(float((hz * power).sum() / power.sum()))),
                 highs=round(float(power[hz > 6000].sum() / power.sum()), 3),
                 length=round((end - start) / RATE, 3),
                 cut=bool(end >= len(y) - 480))
    return found


def measure_programs(box, first, last, again=False, only=None):
    """Every part of each program at three levels, into docs/kits.json. Carries on where it left off.
    With only, that part is measured again in programs already there."""
    from drumlogue import DRUMS, HELD, LOADING, SHORT, called
    ears = Ears()
    done = json.loads(FILE.read_text()) if FILE.exists() else {}
    before = None
    for number in range(first, last + 1):
        name = called(number)
        if (name not in done) if only else (name in done and not again):
            continue
        box.load(number)
        time.sleep(LOADING)
        kit = dict(done[name]) if only else {}
        parts = [only] if only else sorted(DRUMS, key=lambda p: p not in FIRST)

        def record(stream, part, level):
            return ears.hit(stream, lambda: box.on(part, level), lambda: box.off(part), HELD.get(part, SHORT))

        with ears.stream() as stream:
            if only and not measure(record(stream, "BD", LEVELS[-1]))["heard"]:
                sys.exit(f"STOPPED at {name}: the kick came back silent. Is the drumlogue on? Nothing saved for it.")
            for part in parts:
                kit[part] = {}
                for level in LEVELS:
                    y = record(stream, part, level)
                    keep(y, "kits", name, f"{part}-{level}")
                    kit[part][str(level)] = measure(y)
                # A drumlogue that has switched itself off records as quiet kits. Never save one
                if not only and part == FIRST[-1] and not kit["BD"][str(LEVELS[-1])]["heard"]:
                    also = [p for p in FIRST[1:] if not kit[p][str(LEVELS[-1])]["heard"]]
                    sys.exit(f"STOPPED at {name}: the kick came back silent{' and so did ' + ', '.join(also) if also else ''}. "
                             "Is the drumlogue on, and its output in the M6? Nothing saved for it.")
        kit = {part: kit[part] for part in DRUMS}
        done[name] = kit
        save(done)
        same = "  THE SAME AS THE ONE BEFORE: did it load?" if kit == before else ""
        clipped = [p for p, levels in kit.items() if any(m["clipped"] for m in levels.values())]
        silent = [p for p, levels in kit.items() if not levels["127"]["heard"]]
        print(f"{name} measured.{same}" + (f" Clipped: {clipped}" if clipped else "")
              + (f" Silent at 127: {silent}" if silent else ""), flush=True)
        before = kit


def save(done):
    """One program a line, so that changes can be read."""
    lines = [f'  "{name}": {json.dumps(kit, separators=(",", ":"))}' for name, kit in sorted(done.items())]
    FILE.write_text("{\n" + ",\n".join(lines) + "\n}\n")


def keep(y, *where):
    """Saves a take under ~/Downloads/drumlogue-sounds, never in the repo."""
    import wave
    path = SOUNDS.joinpath(*where).with_suffix(".wav")
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(3)
        f.setframerate(RATE)
        whole = (np.clip(y, -1, 1) * (2 ** 23 - 1)).astype("<i4")
        f.writeframes(whole.reshape(-1, 1).view(np.uint8)[:, :3].tobytes())
    return path
