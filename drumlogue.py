"""Plays and controls a Korg drumlogue over USB. Notes and knobs come from map.json."""
import argparse
import heapq
import itertools
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

import hits

HERE = Path(__file__).parent
MAP = json.loads((HERE / "map.json").read_text())
KIT = json.loads((HERE / "kit.json").read_text())
PARTS = {p["name"]: p for p in MAP["multi"]["parts"]}
DRUMS = [name for name in PARTS if name != "FX"]
FULL = {"BD": "kick", "SD": "snare", "LT": "low tom", "HT": "high tom", "CH": "closed hat",
        "OH": "open hat", "RS": "rimshot", "CP": "clap", "SP1": "sample 1", "SP2": "sample 2",
        "MULTI": "synth"}
SHORT = 0.05
HELD = {"MULTI": 0.25}  # its envelope needs time: let go after 50 ms, it says nothing
LOADING = 1.0  # seconds a program change is given before anything plays
AHEAD = 0.06  # a kit is changed this long before the bar it is for
CLOCKED = ("beat", "groove", "play", "set", "compare")  # these send MIDI clock while they play
CLOCK = "drumlogue clock"  # the MIDI port the clock comes out of
TICKS = 24  # to a quarter note
PLAYS = ("drums", "hit", "loop", "beat", "groove", "play")  # these load the reference kit first
BEAT = {"BD": {1: 120, 5: 100, 9: 120, 13: 100}, "SD": {5: 110, 13: 110},
        "CH": {1: 50, 3: 100, 5: 50, 7: 100, 9: 50, 11: 100, 13: 50, 15: 100}}


class Drumlogue:
    def __init__(self, port, first=1, single=None):
        self.port, self.first, self.single = port, first, single
        self.held = {}

    def channel(self, name):
        if self.single:
            return self.single - 1
        return (self.first + PARTS[name]["part"] - 2) % 16

    def note(self, name):
        if self.single:
            return MAP["single"]["notes"][name]
        return 60 if name == "MULTI" else MAP["single"]["notes"][name]

    def on(self, name, velocity):
        self.off(name)
        self.held[name] = True
        self.port.send([0x90 | self.channel(name), self.note(name), velocity])

    def off(self, name):
        if self.held.pop(name, None):
            self.port.send([0x80 | self.channel(name), self.note(name), 0])

    def knobs(self, name):
        if not self.single:
            return PARTS[name]["cc"]
        groups = {"FX": ["MASTER", "DELAY", "REVERB"],
                  "MULTI": ["MULTI", "MULTI_VPM", "MULTI_NOISE", "MULTI_USER"]}
        found = {}
        for group in groups.get(name, [name]):
            found.update(MAP["single"]["cc"][group])
        return found

    def load(self, program):
        """A program, 0 to 127, and the kit it uses. It takes program change on any part's channel."""
        self.quiet()
        self.port.send([0xC0 | ((self.single or self.first) - 1), program])

    def turn(self, name, knob, value):
        self.port.send([0xB0 | self.channel(name), self.knobs(name)[knob], value])

    def quiet(self):
        for name in list(self.held):
            self.off(name)
        for channel in sorted({self.channel(name) for name in DRUMS}):
            for number in MAP["panic"].values():
                self.port.send([0xB0 | channel, number, 0])


def wait_until(when):
    # A Mac can wake a sleeper 10 ms late, so the last stretch is waited out awake
    while (left := when - time.perf_counter()) > 0:
        time.sleep(left - 0.012 if left > 0.013 else 0)


class Clock:
    """MIDI clock for whatever plays along, sent from the same loop as the notes. All times are seconds from bar 1.
    A beat of ticks comes first, then Start, then a tick every 1/24 of a quarter note, the first on bar 1. Song
    Position (sixteenths since Start) goes just before the tick on each later bar line, then Stop at the end."""

    def __init__(self, port, bpm, start, end=None):
        self.port, self.start, self.end = port, start, float("inf") if end is None else end
        self.tick = -TICKS                      # the next one; 0 is on bar 1
        self.each = 60 / bpm / TICKS
        self.base = (-TICKS, -60 / bpm)         # a tick and when it is, to count from
        self.changes = []

    def at(self):
        return self.base[1] + (self.tick - self.base[0]) * self.each

    def tempo(self, when, bpm):
        """The ticks from this time on are this far apart."""
        self.changes.append((when, 60 / bpm / TICKS))

    def until(self, when):
        """Waits until then, sending every tick that falls due on the way. Every wait goes through here."""
        while (due := self.at()) <= when + 1e-6 and due < self.end - 1e-6:
            wait_until(self.start + due)
            if self.tick > 0 and not self.tick % (4 * TICKS):
                sixteenth = self.tick // 6 % 16384
                self.port.send([0xF2, sixteenth & 127, sixteenth >> 7])
            self.port.send([0xF8])
            if self.tick == -1:
                self.port.send([0xFA])
            while self.changes and self.changes[0][0] <= due + 1e-6:
                self.base, self.each = (self.tick, due), self.changes.pop(0)[1]
            self.tick += 1
        wait_until(self.start + when)

    def stop(self):
        self.port.send([0xFC])


def play(box, events, start=None, clock=None):
    """events: (seconds, drum, level), in order, and they may never end.
    Every hit is let go after 50 ms (MULTI after 250), or at that drum's next hit."""
    start = clock.start if clock else start or time.perf_counter() + 0.1
    wait = clock.until if clock else lambda at: wait_until(start + at)
    offs = []

    def release(until):
        while offs and offs[0][0] <= until:
            at, _, name, hit = heapq.heappop(offs)
            if latest[name] == hit:
                wait(at)
                box.off(name)

    latest = {}
    try:
        for hit, (at, name, level) in enumerate(events):
            release(at)
            wait(at)
            box.on(name, level)
            latest[name] = hit
            heapq.heappush(offs, (at + HELD.get(name, SHORT), hit, name, hit))
        release(float("inf"))
        if clock and clock.end < float("inf"):
            clock.until(clock.end)              # the last bar runs out before Stop
    finally:
        if clock:
            clock.stop()


DNA = (HERE / "dna" / "private", HERE / "dna")  # your own beats first; those in private/ stay out of git


def dna_files():
    return {path.stem: path for folder in reversed(DNA) for path in sorted(folder.glob("*.json"))}


def load_dna(name=None):
    files = dna_files()
    name = name or ("set-1" if "set-1" in files else "example")
    if name not in files:
        sys.exit(f"No DNA file called {name}. There is: {', '.join(sorted(files))}")
    return json.loads(files[name].read_text())


def groove_events(beat, bars, bpm, version="clean", times=None):
    """The beat round and round, for ever if times isn't given. Each lane plays the drums in kit.json."""
    step = 60 / bpm / 4
    once = sorted((at - 1 + late, name, level) for lane, hits in beat[version].items()
                  for at, late, level in hits for name in KIT[lane])
    for turn in itertools.count() if times is None else range(times):
        for at, name, level in once:
            yield (turn * bars * 16 + at) * step, name, level


def loop_events(drum, level, bpm, every, layer=None, swap=None):
    """One drum for ever, every so many steps. layer is (drum, level) struck with it: always, or with swap,
    away for that many bars and then there for that many, starting away."""
    step = 60 / bpm / 4
    for n in itertools.count():
        at = n * every * step
        yield at, drum, level
        if layer and (not swap or n * every // (swap * 16) % 2):
            yield at, *layer


def beat_events(bpm, bars):
    step = 60 / bpm / 4
    return sorted(((bar * 16 + at - 1) * step, name, velocity) for bar in range(bars)
                  for name, hits in BEAT.items() for at, velocity in hits.items())


def accented(level):
    """A hat's measured level, pulled apart around 98, which becomes full. Where a kit's loud and soft hats come
    out nearly alike, this gets the difference back."""
    return max(min(level, 30), min(127, 127 + 2 * (level - 98)))  # the softest stay just audible


def live_events(beat, bars, bpm, busy, accent=lambda: True, locked=lambda: True):
    """One bar after another, for ever. busy() is asked as each bar is made up, so a change lands on a bar line."""
    step = 60 / bpm / 4
    was = None
    for n in itertools.count():
        now = busy()
        if now != was:
            print(f"busy {now} from bar {n + 1}", flush=True)
            was = now
        sharp = accent()
        for at, lane, level in hits.bar(beat, n, now, bars, locked()):
            if sharp and lane not in hits.KEEP:
                level = accented(level)
            for name in KIT[lane]:
                yield (n * 16 + at) * step, name, level


GROUPS = {"kick": ("kick",), "snare": ("snare", "layer", "rim"), "hats": ("hat", "open hat")}
BIT = {"kick": 1, "snare": 2, "hats": 4}


def full_from(beat):
    """The first bar (from 0) with kick, snare and hats all in: where a beat starts when it is switched to."""
    has = lambda lane: {(at - 1) // 16 for at, _, _ in beat["clean"].get(lane, [])}
    every = has("kick") & has("snare") & has("hat")
    return min(every) if every else 0


def set_events(saved, first, start, wanted, dropped, say, top=False, bars=None, tempo=lambda: None, clock=None):
    """Beats of one set, a bar at a time, for ever. wanted() and dropped() are asked just before each bar, so a change
    lands on the next bar line. A beat switched to starts at its first full bar, and returns there after its end.
    The tempo is the first beat's own, and stays through every switch until tempo() gives another."""
    at, name, bar, was_out, bpm = 0.0, None, 0, 0, saved["beats"][first]["bpm"]
    wait = clock.until if clock else lambda when: wait_until(start + when)
    for n in itertools.count() if bars is None else range(bars):
        wait(at - AHEAD)
        now, out = wanted() or name or first, dropped()
        beat = saved["beats"][now]
        if now != name:
            bar = 0 if top and name is None else full_from(beat)
            back, name = full_from(beat), now
            say(f"beat {now}")
        if (asked := tempo() or bpm) != bpm or n == 0:
            bpm = asked
            say(f"tempo {bpm:g}")
            if clock:
                clock.tempo(at, bpm)
        if out != was_out:
            say("out: " + (", ".join(g for g in BIT if out & BIT[g]) or "nothing"))
            was_out = out
        muted = {lane for g in BIT if out & BIT[g] for lane in GROUPS[g]}
        step = 60 / bpm / 4
        hits = sorted((s - bar * 16 - 1 + late, drum, level) for lane, found in beat["clean"].items() if lane not in muted
                      for s, late, level in found if bar * 16 < s <= bar * 16 + 16 for drum in KIT[lane])
        for where, drum, level in hits:
            yield at + where * step, drum, level
        at += 16 * step
        bar = bar + 1 if bar + 1 < beat["bars"] else back


LIVE = HERE / "live"  # what the running player reads, and who it is


def keep(name, value):
    LIVE.mkdir(exist_ok=True)
    (LIVE / "new").write_text(str(value))
    (LIVE / "new").replace(LIVE / name)


def kept(name):
    try:
        return int((LIVE / name).read_text())
    except (OSError, ValueError):
        return None


def player():
    """The process id of the player that is running, or None."""
    pid = kept("pid")
    if not pid or pid == os.getpid():
        return None
    command = subprocess.run(["ps", "-p", str(pid), "-o", "command="], capture_output=True, text=True).stdout
    return pid if "drumlogue.py" in command and any(f" {word} " in command for word in ("play", "compare", "set")) else None


def stop_player():
    if pid := player():
        os.kill(pid, signal.SIGTERM)
        for _ in range(100):
            if not player():
                break
            time.sleep(0.02)


def set_up(box, version):
    """A saved sound: its program, then its knobs and levels, then its master volume."""
    box.load(program(version["kit"]))
    for part, knobs in version["knobs"].items():
        for knob, value in knobs.items():
            box.turn(part, knob, value)
    if "master" in version:
        box.turn("FX", "master_volume", version["master"])


def compare_events(box, saved, names, start, say, rounds=None, clock=None):
    """The saved bars again and again, each time in the next of these versions, without losing the beat."""
    block = saved["bars"] * 16 * 60 / saved["bpm"] / 4
    was = None
    wait = clock.until if clock else lambda when: wait_until(start + when)
    for n in itertools.count() if rounds is None else range(rounds * len(names)):
        name = names[n % len(names)]
        version = saved["versions"][name]
        if name != was:
            wait(n * block - AHEAD)
            set_up(box, version)
            say(name)
            was = name
        own = version.get("hits")                  # a version's own beat keeps each hit's own strength
        for at, drum, level in groove_events({"clean": own or saved["hits"]}, saved["bars"], saved["bpm"], times=1):
            yield n * block + at, drum, level if own else version["velocity"]


def announce(name):
    """On the screen, and as a notice where the computer has them."""
    print(f"playing {name}", flush=True)
    if shutil.which("osascript"):
        subprocess.Popen(["osascript", "-e", f"display notification {json.dumps('playing ' + str(name))} with title \"drumlogue\""],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def confirm(box, what, sound, notes):
    """Nothing is played for a listener until a recording shows every drum of it is heard (tools/heard.py).
    sound(box) loads it, notes is one time through. `what` names it: once passed, it isn't checked again."""
    import hashlib
    key = hashlib.sha1(json.dumps([what, notes], sort_keys=True).encode()).hexdigest()
    file = LIVE / "heard.json"
    passed = json.loads(file.read_text()) if file.exists() else []
    if key in passed:
        return
    sys.path.insert(0, str(HERE / "tools"))
    import heard
    print(f"Checking first that every drum is heard: it plays through once, {notes[-1][0]:.0f} s.", flush=True)
    if wrong := heard.faults(heard.check(box, sound, notes)):
        sys.exit("NOT PLAYED. " + "; ".join(wrong))
    print("Every drum heard.", flush=True)
    LIVE.mkdir(exist_ok=True)
    file.write_text(json.dumps(passed + [key]))


def program(text):
    """A01 to H16 as the screen shows them, to 0 to 127."""
    found = re.fullmatch(r"([A-H])(\d{1,2})", text.upper())
    if not found or not 1 <= int(found[2]) <= 16:
        raise argparse.ArgumentTypeError("needs a program from A01 to H16")
    return "ABCDEFGH".index(found[1]) * 16 + int(found[2]) - 1


def called(number):
    return f"{'ABCDEFGH'[number // 16]}{number % 16 + 1:02}"


def find_port(names, wanted="drumlogue"):
    ours = [n for n in names if wanted.lower() in n.lower()]
    if not ours:
        seen = "\n  ".join(names) or "nothing at all"
        sys.exit("I can't see the drumlogue. Is it on, started normally, and is its TO HOST port\n"
                 f"plugged into this computer?\nMIDI I can see:\n  {seen}")
    return next((n for n in ours if "sound" in n.lower()), ours[0])


class RealPort:
    def __init__(self):
        try:
            import rtmidi
        except ImportError:
            sys.exit("python-rtmidi is missing. Start this with ./drumlogue, which sets it up.")
        self.out = rtmidi.MidiOut()
        names = self.out.get_ports()
        self.name = find_port(names)
        self.out.open_port(names.index(self.name))

    def send(self, message):
        self.out.send_message(message)


class ClockPort:
    """A MIDI port of our own, that other programs see as an input. The clock goes out of it."""
    def __init__(self):
        import rtmidi
        self.out = rtmidi.MidiOut()
        self.out.open_virtual_port(CLOCK)

    def send(self, message):
        self.out.send_message(message)


def clock_port():
    try:
        return ClockPort()
    except (ImportError, NotImplementedError, RuntimeError) as why:  # Windows can't make a port of its own
        print(f"No clock will be sent: {why}", flush=True)


def number(low, high):
    def check(text):
        if not text.isdigit() or not low <= int(text) <= high:
            raise argparse.ArgumentTypeError(f"needs a whole number from {low} to {high}")
        return int(text)
    return check


def parser():
    p = argparse.ArgumentParser(prog="./drumlogue", description="Plays and controls the drumlogue.")
    p.add_argument("--single", type=number(1, 16), metavar="CHANNEL",
                   help="if the drumlogue is set to one MIDI channel, not 1-12")
    first = p.add_mutually_exclusive_group()
    first.add_argument("--kit", type=program, metavar="A01..H16",
                       help="load this before playing, not the reference kit in kit.json")
    first.add_argument("--as-is", action="store_true", help="load nothing: keep the knobs as they were turned")
    s = p.add_subparsers(dest="do", required=True, metavar="WHAT")
    s.add_parser("drums", help="every drum in turn: quiet, medium, loud")
    hit = s.add_parser("hit", help="one drum:  hit BD 100")
    hit.add_argument("drum", type=str.upper, choices=DRUMS)
    hit.add_argument("level", type=number(1, 127), nargs="?", default=100)
    loop = s.add_parser("loop", help="one drum over and over, to set its sound:  loop CH")
    loop.add_argument("drum", type=str.upper, choices=DRUMS)
    loop.add_argument("level", type=number(1, 127), nargs="?", default=127)
    loop.add_argument("--bpm", type=number(40, 220), default=126)
    loop.add_argument("--every", type=number(1, 16), default=2, help="steps between hits; 2 is eighths")
    loop.add_argument("--with", dest="layer", type=str.upper, choices=DRUMS, help="a second drum on every hit")
    loop.add_argument("--swap", type=number(1, 16), metavar="BARS", help="the second drum off and on, so many bars each")
    beat = s.add_parser("beat", help="a plain test beat:  beat --bpm 126 --bars 4")
    beat.add_argument("--bpm", type=number(40, 220), default=126)
    beat.add_argument("--bars", type=number(1, 999), default=4)
    groove = s.add_parser("groove", help="one of the beats, until Ctrl-C:  groove 2")
    groove.add_argument("number", nargs="?", help="leave it out to see them all")
    groove.add_argument("--bpm", type=number(40, 220), help="the beat's own tempo if left out")
    groove.add_argument("--times", type=number(1, 999), help="how many times round")
    groove.add_argument("--unchecked", action="store_true", help="don't record it first to see all of it is heard")
    groove.add_argument("--dna", help="which DNA file: set-1 if you have it, or else example")
    groove.add_argument("--heard", action="store_true", help="every hit as measured, with the doubtful kicks")
    live = s.add_parser("play", help="a beat whose smaller hits vary, until stopped:  play 2")
    live.add_argument("number")
    live.add_argument("--busy", type=number(hits.LEAST, hits.MOST), default=hits.USUAL)
    live.add_argument("--bpm", type=number(40, 220), help="the beat's own tempo if left out")
    live.add_argument("--dna", help="which DNA file: set-1 if you have it, or else example")
    busy = s.add_parser("busy", help="while play runs, from the next bar: 1 sparse, 3 as measured, 5 busy")
    busy.add_argument("value", type=number(hits.LEAST, hits.MOST))
    accent = s.add_parser("accent", help="while play runs: loud hats stand out more (on), or as measured (off)")
    accent.add_argument("value", choices=("on", "off"))
    lock = s.add_parser("lock", help="while play runs: the same hats every bar (on), or varying (off)")
    lock.add_argument("value", choices=("on", "off"))
    compare = s.add_parser("compare", help="saved sounds in turn, until stopped:  compare FILE 1 2")
    compare.add_argument("file", type=Path)
    compare.add_argument("versions", nargs="+")
    compare.add_argument("--times", type=number(1, 999), help="how many times round")
    compare.add_argument("--unchecked", action="store_true", help="don't record it first to see all of it is heard")
    knobs = s.add_parser("knobs", help="what can be turned on a drum:  knobs BD")
    knobs.add_argument("part", type=str.upper, choices=list(PARTS))
    turn = s.add_parser("turn", help="turn a knob:  turn BD decay 64")
    turn.add_argument("part", type=str.upper, choices=list(PARTS))
    turn.add_argument("knob", type=str.lower)
    turn.add_argument("value", type=number(0, 127))
    kit = s.add_parser("kit", help="load a program and its kit:  kit A02")
    kit.add_argument("name", type=program, metavar="A01..H16")
    measure = s.add_parser("measure", help="record and measure every part of each program:  measure A01 D16")
    measure.add_argument("first", type=program)
    measure.add_argument("last", type=program, nargs="?")
    measure.add_argument("--only", type=str.upper, choices=DRUMS, help="measure just this part again")
    measure.add_argument("--again", action="store_true", help="also the ones already measured")
    together = s.add_parser("set", help="a set of beats, until stopped:  set FILE 9")
    together.add_argument("file", type=Path)
    together.add_argument("beat", type=int)
    together.add_argument("--top", action="store_true", help="from the beat's first bar, not its first full one")
    together.add_argument("--unchecked", action="store_true", help="don't record them first to see all is heard")
    following = s.add_parser("next", help="while a set plays, another of its beats from the next bar:  next 11")
    following.add_argument("beat", type=int)
    speed = s.add_parser("tempo", help="while a set plays, its tempo from the next bar:  tempo 128.5")
    speed.add_argument("bpm", type=float)
    for word, what in (("out", "leaves"), ("in", "comes back")):
        one = s.add_parser(word, help=f"while a set plays, a drum {what} at the next bar:  {word} hats")
        one.add_argument("group", choices=(*BIT, "all"))
    s.add_parser("stop", help="silence everything")
    return p


def main(argv=None, port=None, ticks=None):
    p = parser()
    a = p.parse_args(argv)
    look = Drumlogue(None, single=a.single)
    if a.do in ("knobs", "turn"):
        knobs = look.knobs(a.part)
        if a.do == "knobs":
            return print(f"{a.part}: {', '.join(knobs)}")
        if a.knob not in knobs:
            p.error(f"{a.part} has no {a.knob}. It has: {', '.join(knobs)}")
    if a.do == "busy":
        if not player():
            sys.exit("Nothing is playing.")
        keep("busy", a.value)
        return print(f"busy {a.value}, from the next bar")
    if a.do in ("accent", "lock"):
        if not player():
            sys.exit("Nothing is playing.")
        keep(a.do, int(a.value == "on"))
        return print(f"{a.do} {a.value}, from the next bar")
    if a.do == "play" and player():
        sys.exit("It is already playing. ./drumlogue stop ends it.")
    if a.do in ("groove", "play"):
        dna = load_dna(a.dna)
        beats = dna["beats"]
        if a.number is None:
            return print(f"{dna['name']}: " + ", ".join(f"{n} ({b['bpm']:.0f})" for n, b in beats.items()))
        if a.number.lstrip("0") not in beats:
            p.error(f"no beat {a.number}. There are: {', '.join(beats)}")
        chosen = beats[a.number.lstrip("0")]
    if a.do in ("next", "out", "in", "tempo"):
        if not player() or kept("beats") is None:
            sys.exit("No set is playing.")
        if a.do == "next":
            if str(a.beat) not in (LIVE / "names").read_text().split():
                sys.exit(f"The set has no beat {a.beat}. It has: {(LIVE / 'names').read_text()}")
            keep("beat", a.beat)
            return print(f"beat {a.beat}, from the next bar")
        if a.do == "tempo":
            if not 40 <= a.bpm <= 220:
                sys.exit("A tempo from 40 to 220.")
            keep("tempo", round(a.bpm * 100))             # kept numbers are whole ones
            return print(f"tempo {a.bpm:g}, from the next bar")
        bits = sum(BIT.values()) if a.group == "all" else BIT[a.group]
        out = (kept("out") or 0) | bits if a.do == "out" else (kept("out") or 0) & ~bits
        keep("out", out)
        return print(f"{a.group} {a.do}, from the next bar")
    if a.do == "set":
        together = json.loads(a.file.read_text())
        if str(a.beat) not in together["beats"]:
            p.error(f"no beat {a.beat}. There are: {', '.join(together['beats'])}")
        if player():
            sys.exit("It is already playing. ./drumlogue stop ends it.")
    if a.do == "stop":
        stop_player()
    if a.do == "compare":
        saved = json.loads(a.file.read_text())
        if missing := [n for n in a.versions if n not in saved["versions"]]:
            p.error(f"no version {missing[0]}. There are: {', '.join(saved['versions'])}")
        if player():
            sys.exit("It is already playing. ./drumlogue stop ends it.")
    real = port is None
    port = port or RealPort()
    box = Drumlogue(port, single=a.single)
    print(f"Connected: {getattr(port, 'name', 'pretend drumlogue')}")
    if real and a.do in CLOCKED:
        ticks = clock_port()

    def timed(bpm, wait=0.1, end=None):
        """When bar 1 is, and the clock that leads up to it: a beat later than without one, for its lead-in."""
        start = time.perf_counter() + (max(wait, 0.2 + 60 / bpm) if ticks else wait)
        return start, Clock(ticks, bpm, start, end) if ticks else None

    def stop(*_):
        raise KeyboardInterrupt

    signal.signal(signal.SIGTERM, stop)
    if a.do == "kit":
        box.load(a.name)
        time.sleep(LOADING)
        return print(f"Loaded {called(a.name)}")
    if a.do == "turn":
        box.turn(a.part, a.knob, a.value)
        time.sleep(0.05)
        return print(f"{a.part} {a.knob} is now {a.value}")
    try:
        if a.do == "play":
            keep("busy", a.busy)
            keep("accent", 1)
            keep("lock", 1)
            keep("pid", os.getpid())
        if a.do == "set":
            sound = lambda b: set_up(b, together["sound"])
            for name, beat in together["beats"].items() if real and not a.unchecked else ():
                print(f"beat {name}:", end=" ", flush=True)
                confirm(box, [together["sound"], name], sound,
                        list(groove_events(beat, beat["bars"], beat["bpm"], times=1)))
                print()
            keep("beats", len(together["beats"]))
            (LIVE / "names").write_text(" ".join(together["beats"]))
            keep("beat", a.beat)
            keep("out", 0)
            keep("tempo", 0)
            keep("pid", os.getpid())
            sound(box)
            time.sleep(LOADING)
            start, clock = timed(together["beats"][str(a.beat)]["bpm"], 0.2)
            play(box, set_events(together, str(a.beat), start, lambda: str(kept("beat") or ""),
                                 lambda: kept("out") or 0, lambda text: print(text, flush=True), a.top,
                                 tempo=lambda: (kept("tempo") or 0) / 100 or None, clock=clock), start, clock)
        if a.do == "compare":
            keep("pid", os.getpid())
            for name in dict.fromkeys(a.versions) if real and not a.unchecked else ():
                version = saved["versions"][name]
                own = version.get("hits")
                beat = {"clean": own or saved["hits"]}
                notes = [(t, drum, level if own else version["velocity"])
                         for t, drum, level in groove_events(beat, saved["bars"], saved["bpm"], times=1)]
                confirm(box, version, lambda b: set_up(b, version), notes)
            length = a.times and a.times * len(a.versions) * saved["bars"] * 16 * 60 / saved["bpm"] / 4
            start, clock = timed(saved["bpm"], LOADING, length)
            play(box, compare_events(box, saved, a.versions, start, announce, a.times, clock), start, clock)
        first = a.kit
        if first is None and KIT["reference"] and not a.as_is:
            first = program(KIT["reference"])
        if first is not None and a.do in PLAYS:
            box.load(first)
            print(f"Loaded {called(first)}", flush=True)
            time.sleep(LOADING)
        if a.do == "drums":
            print("Each drum plays three times: quiet, medium, loud.")
            for name in DRUMS:
                print(f"  {name:6}{FULL[name]}", flush=True)
                play(box, [(0, name, 30), (0.5, name, 80), (1.0, name, 127)])
                time.sleep(0.5)
        elif a.do == "hit":
            play(box, [(0, a.drum, a.level)])
            time.sleep(1)
        elif a.do == "loop":
            print(f"{FULL[a.drum]}, level {a.level}, over and over. Ctrl-C stops it.", flush=True)
            if a.layer:
                print(f"{FULL[a.layer]} with it" + (f", off and on every {a.swap} bars, off first." if a.swap else "."),
                      flush=True)
            play(box, loop_events(a.drum, a.level, a.bpm, a.every, a.layer and (a.layer, a.level), a.swap))
        elif a.do == "beat":
            print(f"{a.bars} bars at {a.bpm}. Ctrl-C stops it.")
            start, clock = timed(a.bpm, end=a.bars * 16 * 60 / a.bpm / 4)
            play(box, beat_events(a.bpm, a.bars), start, clock)
            time.sleep(0.5)
        elif a.do == "measure":
            import hear
            hear.measure_programs(box, a.first, a.first if a.last is None else a.last, a.again, a.only)
        elif a.do == "play":
            bpm = a.bpm or chosen["bpm"]
            print(f"{dna['name']} {a.number.lstrip('0')} at {bpm:g}. ./drumlogue stop ends it.", flush=True)
            last = [a.busy]

            def busy():
                last[0] = kept("busy") or last[0]  # a file that can't be read changes nothing
                return last[0]

            start, clock = timed(bpm)
            play(box, live_events(chosen["clean"], dna["bars"], bpm, busy, lambda: kept("accent") != 0,
                                 lambda: kept("lock") != 0), start, clock)
        elif a.do == "groove":
            bpm = a.bpm or chosen["bpm"]
            print(f"{dna['name']} {a.number.lstrip('0')} at {bpm:g}. Ctrl-C stops it.", flush=True)
            if real and not a.unchecked:
                which = "heard" if a.heard else "clean"
                sound = (lambda b: b.load(first)) if first is not None else (lambda b: None)
                confirm(box, first, sound, list(groove_events(chosen, dna["bars"], bpm, which, 1)))
                sound(box)
                time.sleep(LOADING)
            start, clock = timed(bpm, end=a.times and a.times * dna["bars"] * 16 * 60 / bpm / 4)
            play(box, groove_events(chosen, dna["bars"], bpm, "heard" if a.heard else "clean", a.times), start, clock)
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        box.quiet()
        time.sleep(0.05)


if __name__ == "__main__":
    main()
