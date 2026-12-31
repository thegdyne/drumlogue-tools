"""Hears a short section once, measures it closely, and saves numbers, never sound.

usage: <python with numpy, scipy, torch, demucs> tools/section.py --out <folder> [--longest 90] [--audio <file>]

It waits as long as it takes for the sound to start: nothing before then counts. It needs no start of a track and no
earlier numbers. The sound stays in memory, so that it can be measured again without another hearing: each time
<folder>/again.py is new it is run, with `x`, `rate`, `stems` and `out`. Make <folder>/done to drop the sound and end.
"""
import argparse
import json
import queue
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import capture

HEARD, ENDED, SHORTEST = -70, 6.0, 15.0     # dB that counts as sound; seconds of quiet that end it; less is not it


def listen(command, longest):
    p = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    rate, chunks = [None], queue.Queue()

    def news():
        for line in p.stderr:
            words = line.decode(errors="replace").split()
            if words[:1] == ["rate"]:
                rate[0] = int(words[1])
            elif words:
                print(" ".join(words), flush=True)

    def sound():
        while raw := p.stdout.read(8 * 1024):
            chunks.put(raw)
        chunks.put(None)

    for job in (news, sound):
        threading.Thread(target=job, daemon=True).start()
    taken, have, quiet, flowing = [], 0.0, 0.0, False
    try:
        while True:
            try:
                raw = chunks.get(timeout=1.0)
            except queue.Empty:                       # some senders give nothing at all while nothing plays
                if taken and have > SHORTEST:
                    return np.concatenate(taken), rate[0]
                continue
            if raw is None:
                if taken:
                    return np.concatenate(taken), rate[0]
                sys.exit("The listening program stopped.")
            x = np.frombuffer(raw[:len(raw) // 8 * 8], "float32").reshape(-1, 2)
            if rate[0] is None:
                continue
            if not flowing:
                print(f"LISTENING at {rate[0]} Hz", flush=True)
                flowing = True
            loud = 10 * np.log10(np.mean(x.astype(float) ** 2) + 1e-24) > HEARD
            if not taken:
                if not loud:
                    continue
                print("hearing it", flush=True)
            taken.append(x.copy())
            have += len(x) / rate[0]
            quiet = 0.0 if loud else quiet + len(x) / rate[0]
            if quiet > ENDED and have - quiet < SHORTEST:      # a stray noise: wait again
                print("too short to be it, waiting again", flush=True)
                taken, have, quiet = [], 0.0, 0.0
            elif quiet > ENDED or have > longest:
                return np.concatenate(taken), rate[0]
    finally:
        p.terminate()


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--longest", type=float, default=90)
    a.add_argument("--audio", type=Path, help="measure this recording instead of listening")
    a.add_argument("--settings", type=Path, default=HERE.parent / "settings.json")
    a = a.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    if a.audio:
        x, rate = capture.read_audio(a.audio)
    else:
        settings = json.loads(a.settings.read_text())
        x, rate = listen([str(Path(settings["hear"][0]).expanduser()), *settings["hear"][1:]], a.longest)
        x = x.astype(float)
    print(f"Heard {len(x) / rate:.1f} s. The sound is in memory. Separating the drums.", flush=True)
    stems, ran = {}, None
    space = {"x": x, "rate": rate, "out": a.out, "stems": stems}
    try:
        stems.update(capture.separate(x, rate))
        capture.keep(x, rate, stems, a.out / "curves.npz")
        print("Saved the close curves.", flush=True)
    except Exception:
        traceback.print_exc()
    print("READY for more measuring.", flush=True)
    began = time.time()
    while not (a.out / "done").exists() and time.time() - began < 4 * 3600:
        script = a.out / "again.py"
        if script.exists() and script.stat().st_mtime != ran:
            ran = script.stat().st_mtime
            try:
                exec(compile(script.read_text(), str(script), "exec"), dict(space))
                print("RAN", flush=True)
            except Exception:
                traceback.print_exc()
                print("FAILED", flush=True)
            sys.stdout.flush()
        time.sleep(1)
    print("The sound is dropped.", flush=True)


if __name__ == "__main__":
    main()
