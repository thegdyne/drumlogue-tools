import contextlib
import io
import itertools
import json
import os
import signal
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).parent.parent))
sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))
import drumlogue as d
import hits
import make_dna

try:
    import numpy as np
    import hear
except ImportError:
    hear = None


class Pretend:
    def __init__(self):
        self.got = []

    def send(self, message):
        length = 2 if message[0] & 0xF0 == 0xC0 else 3  # a program change is two bytes
        assert len(message) == length and message[0] >= 0x80 and all(0 <= b < 128 for b in message[1:])
        self.got.append((time.perf_counter(), *message))

    def notes_on(self):
        return [m for m in self.got if m[1] & 0xF0 == 0x90]

    def changes(self):
        return [m[1:] for m in self.got if m[1] & 0xF0 == 0xC0]

    def hanging(self):
        down = set()
        for _, status, *rest in self.got:
            note = rest[0]
            key = (status & 15, note)
            if status & 0xF0 == 0x90:
                assert key not in down, "struck again before being let go"
                down.add(key)
            elif status & 0xF0 == 0x80:
                down.discard(key)
        return down


d.KIT["reference"] = None
d.LIVE = Path(tempfile.mkdtemp())  # or "stop" here would stop a player that is really running


class Ticks:
    def __init__(self):
        self.got = []

    def send(self, message):
        self.got.append((time.perf_counter(), *message))

    def kinds(self):
        return [m[1] for m in self.got]


def clocked(*argv):
    port, ticks = Pretend(), Ticks()
    with contextlib.redirect_stdout(io.StringIO()):
        d.main(list(argv), port, ticks)
    return port, ticks


def run(*argv):
    port = Pretend()
    with contextlib.redirect_stdout(io.StringIO()) as said:
        d.main(list(argv), port)
    return port, said.getvalue()


class Tests(unittest.TestCase):
    def test_clock_leads_in_counts_and_stops(self):
        port, ticks = clocked("beat", "--bpm", "220", "--bars", "3")
        kinds = ticks.kinds()
        self.assertEqual(kinds[:26], [0xF8] * 24 + [0xFA, 0xF8])
        self.assertEqual(kinds[-1], 0xFC)
        self.assertEqual(kinds.count(0xF8), 24 + 3 * 96)
        places = [(kinds[:i].count(0xF8) - 24, m[2] + 128 * m[3]) for i, m in enumerate(ticks.got) if m[1] == 0xF2]
        self.assertEqual(places, [(96, 16), (192, 32)])
        times = [m[0] for m in ticks.got if m[1] == 0xF8]
        self.assertAlmostEqual(times[-1] - times[0], (len(times) - 1) * 60 / 220 / 24, delta=0.005)
        self.assertAlmostEqual(port.notes_on()[0][0], times[24], delta=0.003)

    def test_clock_goes_on_through_a_bar_with_no_drums_and_a_change_of_tempo(self):
        ticks, start = Ticks(), time.perf_counter() + 0.35
        saved = {"beats": {"9": {"bpm": 200, "bars": 1, "clean": {"kick": [[1, 0, 100]]}}}}
        out, tempo = iter([0, 7, 0]), iter([None, None, 220])
        clock = d.Clock(ticks, 200, start, end=2 * 96 * 60 / 200 / 24 + 96 * 60 / 220 / 24)
        d.play(d.Drumlogue(Pretend()), d.set_events(saved, "9", start, lambda: "9", lambda: next(out), lambda _: None,
                                                    bars=3, tempo=lambda: next(tempo), clock=clock), clock=clock)
        times = [m[0] for m in ticks.got if m[1] == 0xF8]
        self.assertEqual(len(times), 24 + 3 * 96)
        gaps = [b - a for a, b in zip(times, times[1:])]
        for wanted, some in ((60 / 200 / 24, gaps[:24 + 192]), (60 / 220 / 24, gaps[24 + 192:])):
            self.assertAlmostEqual(sorted(some)[len(some) // 2], wanted, delta=0.0002)
            self.assertLess(max(some), wanted + 0.006)

    def test_clock_says_stop_when_the_player_is_stopped_or_fails(self):
        def broken():
            yield 0, "BD", 100
            raise KeyboardInterrupt

        ticks = Ticks()
        with self.assertRaises(KeyboardInterrupt):
            d.play(d.Drumlogue(Pretend()), broken(), clock=d.Clock(ticks, 220, time.perf_counter() + 0.3))
        self.assertEqual(ticks.kinds()[-1], 0xFC)

    def test_no_clock_for_single_drums(self):
        _, ticks = clocked("hit", "BD")
        self.assertEqual(ticks.got, [])

    def test_every_drum_has_its_own_channel_and_three_levels(self):
        port, _ = run("drums")
        hits = [(s & 15, v) for _, s, _, v in port.notes_on()]
        self.assertEqual(hits, [(c, v) for c in range(11) for v in (30, 80, 127)])
        self.assertFalse(port.hanging())

    def test_single_channel_uses_korgs_notes(self):
        port, _ = run("--single", "10", "hit", "SD", "90")
        self.assertEqual(port.notes_on()[0][1:], (0x99, 40, 90))

    def test_beat_is_on_time_and_lets_go(self):
        port, _ = run("beat", "--bpm", "220", "--bars", "2")
        kicks = [t for t, s, _, _ in port.notes_on() if s & 15 == 0]
        gaps = [b - a for a, b in zip(kicks, kicks[1:])]
        self.assertEqual(len(kicks), 8)
        for gap in gaps:
            self.assertAlmostEqual(gap, 60 / 220, delta=0.005)
        self.assertFalse(port.hanging())

    def test_stopping_partway_leaves_nothing_hanging(self):
        threading.Timer(0.12, os.kill, (os.getpid(), signal.SIGTERM)).start()
        port, said = run("beat", "--bars", "50")
        self.assertIn("Stopped", said)
        self.assertFalse(port.hanging())
        self.assertEqual(port.got[-1][2], 123)

    def test_knobs(self):
        port, _ = run("turn", "bd", "Decay", "64")
        self.assertEqual([m[1:] for m in port.got], [(0xB0, 23, 64)])
        port, _ = run("turn", "FX", "master1", "5")
        self.assertEqual([m[1:] for m in port.got], [(0xBB, 46, 5)])

    def test_wrong_things_are_refused(self):
        for bad in (["hit", "BD", "200"], ["hit", "XX"], ["turn", "BD", "wobble", "3"], ["groove", "99"], []):
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                run(*bad)

    def test_groove_plays_every_hit_in_order_and_lets_go(self):
        port, _ = run("groove", "02", "--dna", "example", "--times", "2", "--bpm", "220")
        lanes = d.load_dna("example")["beats"]["2"]["clean"]
        self.assertEqual(len(port.notes_on()), 2 * sum(len(h) for h in lanes.values()))
        self.assertFalse(port.hanging())

    def test_groove_never_ends_by_itself_and_stops_clean(self):
        threading.Timer(1.0, os.kill, (os.getpid(), signal.SIGTERM)).start()
        port, said = run("groove", "1", "--dna", "example")
        self.assertIn("Stopped", said)
        self.assertGreater(len(port.notes_on()), 5)
        self.assertFalse(port.hanging())

    def test_loop_is_steady_and_stops_clean(self):
        threading.Timer(1.5, os.kill, (os.getpid(), signal.SIGTERM)).start()
        port, said = run("loop", "ch")
        times = [m[0] for m in port.notes_on()]
        self.assertGreaterEqual(len(times), 5)
        for one, two in zip(times, times[1:]):
            self.assertAlmostEqual(two - one, 60 / 126 / 2, delta=0.005)
        self.assertEqual({m[1:] for m in port.notes_on()}, {(0x94, 42, 127)})
        self.assertIn("Stopped", said)
        self.assertFalse(port.hanging())

    def test_every_beat_is_in_order_across_the_loop_and_in_range(self):
        for name in d.dna_files():
            dna = d.load_dna(name)
            for number, beat in dna["beats"].items():
                for version in ("clean", "heard"):
                    events = list(d.groove_events(beat, dna["bars"], beat["bpm"], version, 3))
                    times = [e[0] for e in events]
                    self.assertEqual(times, sorted(times), number)
                    self.assertGreater(times[0], -0.1)
                    self.assertTrue(all(1 <= e[2] <= 127 for e in events))

    def test_kick_and_snare_never_change_and_every_hit_was_measured(self):
        for name in d.dna_files():
            dna = d.load_dna(name)
            bars = dna["bars"]
            for number, beat in dna["beats"].items():
                beat = beat["clean"]
                measured = {(lane, (at - 1) % 16 + late, level) for lane, found in beat.items()
                            for at, late, level in found}
                for n in range(bars * 8):
                    before = set()
                    for busy in range(1, 6):
                        got = hits.bar(beat, n, busy, bars)
                        self.assertEqual(got, hits.bar(beat, n, busy, bars))
                        self.assertEqual(got, sorted(got))
                        self.assertTrue({(lane, at, level) for at, lane, level in got} <= measured, number)
                        for lane in hits.KEEP:
                            self.assertEqual([(at, level) for at, l, level in got if l == lane],
                                             [((at - 1) % 16 + late, level) for at, late, level in beat.get(lane, [])
                                              if (at - 1) // 16 == n % bars])
                        steps = {round(at) for at, lane, _ in got if lane not in hits.KEEP}
                        self.assertTrue(before <= steps, f"{name} {number} bar {n} busy {busy}")
                        before = steps

    def test_the_smaller_hits_vary_after_the_first_time_through(self):
        beat = {"kick": [], "hat": [[bar * 16 + step, 0.0, 60 + bar] for bar in range(8) for step in (3, 11)]}
        level = lambda n: [v for _, _, v in hits.bar(beat, n, 3, 8)]
        self.assertEqual([level(n) for n in range(8)], [[60 + n] * 2 for n in range(8)])
        self.assertEqual(level(8), [60, 60])
        self.assertEqual(level(9)[0], 61)
        self.assertNotEqual(level(9)[1], 61)
        self.assertNotEqual(level(9), level(17))

    def test_locked_is_the_same_hats_every_bar_from_the_usual_one(self):
        odd = [[1, 0.0, 50]]
        beat = {"hat": odd + [[bar * 16 + 3, 0.0, 70] for bar in range(1, 8)],
                "kick": [[bar * 16 + 1, 0.0, 100 + bar] for bar in range(8)]}
        for n in range(24):
            got = hits.bar(beat, n, 3, 8, True)
            self.assertEqual([(at, v) for at, lane, v in got if lane == "hat"], [(2.0, 70)])
            self.assertEqual([v for _, lane, v in got if lane == "kick"], [100 + n % 8])

    def test_busy_changes_on_a_bar_line(self):
        dna = d.load_dna("example")
        beat = dna["beats"]["2"]["clean"]
        setting = [1]
        with contextlib.redirect_stdout(io.StringIO()):
            events = d.live_events(beat, dna["bars"], 120, lambda: setting[0])
            first = next(events)
            setting[0] = 5  # asked in the middle of a bar
            got = [first] + list(itertools.islice(events, 200))
        bar = 2.0
        count = lambda n, busy: len(hits.bar(beat, n, busy, dna["bars"], True))
        for n, busy in ((0, 1), (1, 5)):
            self.assertEqual(sum(n * bar - 0.05 <= t < (n + 1) * bar - 0.05 for t, _, _ in got), count(n, busy))

    def test_accent_moves_the_hats_and_leaves_kick_and_snare(self):
        beat = {"kick": [[1, 0.0, 100]], "hat": [[3, 0.0, 66], [5, 0.0, 98]]}
        for on, hats in ((True, [63, 127]), (False, [66, 98])):
            with contextlib.redirect_stdout(io.StringIO()):
                got = list(itertools.islice(d.live_events(beat, 1, 120, lambda: 3, lambda: on), 3))
            self.assertEqual([v for _, _, v in got], [100, *hats])

    def test_compare_takes_the_versions_in_turn_on_the_beat(self):
        saved = {"bpm": 220, "bars": 1, "hits": {"kick": [[1, 0.0, 100], [9, 0.0, 100]]},
                 "versions": {"1": {"kit": "D13", "velocity": 90, "knobs": {}, "master": 100},
                              "2": {"kit": "A08", "velocity": 80, "knobs": {"BD": {"decay": 80}}}}}
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(d, "announce", lambda name: None):
            file = Path(folder) / "v.json"
            file.write_text(json.dumps(saved))
            port, _ = run("compare", str(file), "1", "2", "--times", "1")
        self.assertEqual(port.changes(), [(0xC0, 60), (0xC0, 7)])
        self.assertEqual([m[3] for m in port.notes_on()], [90, 90, 80, 80])
        self.assertIn((0xB0, 23, 80), [m[1:] for m in port.got])
        times = [m[0] for m in port.notes_on()]
        for one, two in zip(times, times[1:]):
            self.assertAlmostEqual(two - one, 60 / 220 * 2, delta=0.01)
        self.assertFalse(port.hanging())

    def test_a_version_may_have_its_own_beat_and_any_name(self):
        saved = {"bpm": 220, "bars": 1, "hits": {"kick": [[1, 0.0, 100]]},
                 "versions": {"1": {"kit": "D13", "velocity": 90, "knobs": {}},
                              "new": {"kit": "D13", "velocity": 80, "knobs": {}, "hits": {"rim": [[5, 0.0, 100]]}}}}
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(d.subprocess, "Popen") as told:
            file = Path(folder) / "v.json"
            file.write_text(json.dumps(saved))
            port, _ = run("compare", str(file), "1", "new", "--times", "1")
        self.assertEqual([m[3] for m in port.notes_on()], [90, 100])
        self.assertEqual(len({m[1] for m in port.notes_on()}), 2)
        if told.called:
            self.assertIn("playing new", told.call_args[0][0][-1])

    def test_a_beat_that_is_not_all_heard_is_not_played_and_one_that_passed_is_not_checked_again(self):
        import types
        saw = []
        fake = types.SimpleNamespace(check=lambda box, sound, notes: saw.append(len(notes)) or {},
                                     faults=lambda report: ["SD: not heard"] if len(saw) == 1 else [])
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(d, "LIVE", Path(folder)), \
                mock.patch.dict(sys.modules, {"heard": fake}), contextlib.redirect_stdout(io.StringIO()):
            box = d.Drumlogue(Pretend())
            notes = [(0.0, "SD", 100)]
            with self.assertRaises(SystemExit):
                d.confirm(box, "v", lambda b: None, notes)
            d.confirm(box, "v", lambda b: None, notes)
            d.confirm(box, "v", lambda b: None, notes)
        self.assertEqual(len(saw), 2)

    def test_a_set_changes_beat_and_drops_drums_on_the_bar(self):
        def beat(bpm, note):
            clean = {"kick": [[1, 0.0, note], [17, 0.0, note]], "hat": [[3, 0.0, note], [19, 0.0, note]],
                     "snare": [[5, 0.0, note], [21, 0.0, note]]}
            return {"bpm": bpm, "bars": 2, "clean": clean}
        saved = {"beats": {"9": beat(220, 90), "11": beat(110, 50)}}
        wanted, out = iter(["9", "11", "11", "11"]), iter([0, 0, 5, 0])      # asked once a bar; 5 is kick and hats
        got = list(d.set_events(saved, "9", time.perf_counter() - 100, lambda: next(wanted), lambda: next(out),
                                lambda text: None, bars=4))
        one = two = 60 / 220 * 4                                           # the tempo stays when the beat changes
        within = lambda a, z: [(n, v) for t, n, v in got if a - 0.01 <= t < z - 0.01]
        self.assertEqual(within(0, one), [("BD", 90), ("CH", 90), ("SD", 90)])
        self.assertEqual(within(one, one + two), [("BD", 50), ("CH", 50), ("SD", 50)])
        self.assertEqual(within(one + two, one + 2 * two), [("SD", 50)])
        self.assertEqual(within(one + 2 * two, one + 3 * two), [("BD", 50), ("CH", 50), ("SD", 50)])

    def test_a_sets_tempo_changes_only_when_asked(self):
        beat = {"bpm": 200, "bars": 1, "clean": {"kick": [[1, 0.0, 100]], "snare": [], "hat": []}}
        tempo = iter([None, None, 100, 100])
        got = list(d.set_events({"beats": {"9": beat}}, "9", time.perf_counter() - 100, lambda: "9", lambda: 0,
                                lambda text: None, bars=4, tempo=lambda: next(tempo)))
        gaps = [round(b[0] - a[0], 2) for a, b in zip(got, got[1:])]
        self.assertEqual(gaps, [1.2, 1.2, 2.4])

    def test_play_runs_until_stopped_and_busy_needs_a_player(self):
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(d, "LIVE", Path(folder)):
            with self.assertRaises(SystemExit):
                run("busy", "4")
            threading.Timer(1.0, os.kill, (os.getpid(), signal.SIGTERM)).start()
            port, said = run("play", "1", "--dna", "example")
        self.assertIn("busy 3 from bar 1", said)
        self.assertGreater(len(port.notes_on()), 3)
        self.assertFalse(port.hanging())

    def test_the_snares_shadow_is_not_a_kick(self):
        hit = lambda step, bright, level=100: {"bar": 1, "step": step, "late": 0.0, "velocity": level, "bright_hz": bright}
        measured = {"bpm": 120.0, "hits": {"kick": [hit(1, 100), hit(5, 400), hit(9, 100), hit(13, 110)],
                                           "snare": [hit(5, 900), hit(13, 900)], "hat": [hit(3, 8000)]}}
        beat = make_dna.convert(measured)
        steps = lambda version: [step for step, _, _ in beat[version]["kick"]]
        self.assertEqual(steps("clean"), [1, 9, 13])  # 13 is on a snare too, but sounds like a kick
        self.assertEqual(steps("heard"), [1, 5, 9, 13])

    def test_dna_names_nothing(self):
        for name in d.dna_files():
            dna = d.load_dna(name)
            self.assertEqual(set(dna), {"name", "bars", "beats"})
            for number, beat in dna["beats"].items():
                self.assertTrue(number.isdigit())
                self.assertEqual(set(beat), {"bpm", "clean", "heard"})

    def test_loop_layer_is_away_then_there_for_so_many_bars(self):
        events = list(itertools.islice(d.loop_events("BD", 127, 120, 4, ("MULTI", 90), 2), 48))
        bar = 2.0
        kicks = [t for t, name, _ in events if name == "BD"]
        layer = [(t, level) for t, name, level in events if name == "MULTI"]
        self.assertEqual({level for _, level in layer}, {90})
        self.assertTrue(all(int(t // (2 * bar)) % 2 == 1 and t in kicks for t, _ in layer))
        self.assertEqual(layer[0][0], 2 * bar)
        self.assertEqual(len(layer), 16)
        always = list(itertools.islice(d.loop_events("BD", 127, 120, 4, ("MULTI", 90)), 4))
        self.assertEqual([name for _, name, _ in always], ["BD", "MULTI", "BD", "MULTI"])

    def test_kit_is_a_program_change(self):
        self.assertEqual([d.program(n) for n in ("A01", "a2", "B14", "E01", "H16")], [0, 1, 29, 64, 127])
        self.assertEqual([d.called(n) for n in (0, 29, 127)], ["A01", "B14", "H16"])
        port, said = run("kit", "B14")
        self.assertEqual(port.changes(), [(0xC0, 29)])
        self.assertIn("B14", said)
        self.assertEqual(port.notes_on(), [])
        port, _ = run("--single", "10", "kit", "A02")
        self.assertEqual(port.changes(), [(0xC9, 1)])
        for bad in ("I01", "A17", "A0", "2"):
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                run("kit", bad)

    def test_the_synth_is_held_long_enough_to_speak(self):
        for drum, held in (("MULTI", 0.25), ("BD", 0.05)):
            port, _ = run("hit", drum)
            on, off = [m for m in port.got if m[1] & 0xF0 in (0x90, 0x80)][:2]
            self.assertAlmostEqual(off[0] - on[0], held, delta=0.01)

    def test_playing_loads_the_reference_kit_first(self):
        with mock.patch.dict(d.KIT, {"reference": "D13"}), mock.patch.object(d, "LOADING", 0):
            for argv, loaded in ((["hit", "BD"], [(0xC0, 60)]), (["--kit", "A02", "hit", "BD"], [(0xC0, 1)]),
                                 (["--as-is", "hit", "BD"], []), (["turn", "BD", "decay", "9"], []), (["stop"], [])):
                port, _ = run(*argv)
                self.assertEqual(port.changes(), loaded, argv)
            port, _ = run("hit", "BD")
            kinds = [m[1] & 0xF0 for m in port.got]
            self.assertLess(kinds.index(0xC0), kinds.index(0x90))

    def test_finding_the_port(self):
        self.assertEqual(d.find_port(["M6", "drumlogue KBD/KNOB", "drumlogue SOUND"]), "drumlogue SOUND")
        self.assertEqual(d.find_port(["Launchpad", "drumlogue"]), "drumlogue")
        with self.assertRaises(SystemExit):
            d.find_port(["Launchpad"])


@unittest.skipUnless(hear, "needs numpy: run with ~/.venvs/midi/bin/python")
class Hearing(unittest.TestCase):
    def burst(self, hz, decay, size=0.5, seconds=2.0):
        t = np.arange(int(seconds * hear.RATE)) / hear.RATE
        y = size * np.sin(2 * np.pi * hz * t) * np.exp(-t / decay)
        noise = np.random.default_rng(1).normal(0, 2e-5, len(t) + 4800)
        return np.concatenate([np.zeros(4800), y]) + noise

    def test_a_kick_and_a_hat_are_told_apart(self):
        kick, hat = hear.measure(self.burst(60, 0.1)), hear.measure(self.burst(8000, 0.02, 0.1))
        self.assertLess(kick["bright"], 200)
        self.assertGreater(hat["highs"], 0.9)
        self.assertGreater(kick["loud"], hat["loud"] + 10)
        self.assertAlmostEqual(kick["length"], 0.1 * np.log(100), delta=0.05)
        self.assertAlmostEqual(hat["length"], 0.02 * np.log(100), delta=0.02)

    def test_silence_is_not_a_hit_and_a_late_blip_is_not_length(self):
        self.assertFalse(hear.measure(self.burst(60, 0.1, 0.0))["heard"])
        y = self.burst(8000, 0.02, 0.05)
        y[80000:80100] += 0.001
        self.assertLess(hear.measure(y)["length"], 0.2)


    def test_measuring_stops_at_a_silent_kit_and_does_not_save_it(self):
        burst, hushed = self.burst(100, 0.05), np.zeros(9600)
        programs = []

        class Ears:
            def stream(self):
                return contextlib.nullcontext()

            def hit(self, stream, on, off, held):
                on()
                off()
                return hushed if port.changes()[-1][1] == 1 else burst

        port = Pretend()
        with tempfile.TemporaryDirectory() as folder, \
                mock.patch.multiple(hear, Ears=Ears, keep=lambda *a: None, FILE=Path(folder) / "m.json"), \
                mock.patch.object(d, "LOADING", 0):
            with self.assertRaises(SystemExit) as stopped, contextlib.redirect_stdout(io.StringIO()):
                d.main(["measure", "A01", "A03"], port)
            saved = json.loads(hear.FILE.read_text())
        self.assertIn("A02", str(stopped.exception))
        self.assertEqual(list(saved), ["A01"])
        self.assertEqual(list(saved["A01"]), d.DRUMS)
        self.assertEqual(len(port.changes()), 2)
        self.assertEqual(len(port.notes_on()), 33 + 9)
        self.assertFalse(port.hanging())


if __name__ == "__main__":
    unittest.main()
