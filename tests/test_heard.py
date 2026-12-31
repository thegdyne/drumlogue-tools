"""The check that every planned drum is heard, on made-up recordings."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))

try:
    import numpy as np
    import heard
except ImportError:
    heard = None

RATE = 48000


def drum(hz, seconds, level=0.3, seed=0):
    t = np.arange(int(seconds * RATE)) / RATE
    wave = np.random.default_rng(seed).normal(0, 0.4, len(t)) if hz is None else np.sin(2 * np.pi * hz * t)
    return level * wave * np.exp(-6 * t / seconds)


SOUNDS = {"BD": drum(55, 0.3), "SD": drum(250, 0.15) + drum(None, 0.15, 0.2, 1), "CH": drum(11000, 0.05, 0.1),
          "tom": drum(130, 0.15, 0.15), "quiet": drum(250, 0.15, 0.01)}
NOTES = [(bar * 1.9 + step * 0.11875, name, 100) for bar in range(4)
         for name, steps in (("BD", (0, 8)), ("SD", (4, 12)), ("CH", range(0, 16, 2))) for step in steps]


def record(notes, silenced=lambda t, name: False, drift=1.0, gain=None):
    rng = np.random.default_rng(9)
    y = rng.normal(0, 1e-4, int((max(t for t, _, _ in notes) + 2) * RATE))
    for t, name, _ in notes:
        if not silenced(t, name):
            i = int((t * drift + 0.03) * RATE)
            s = SOUNDS[name] * (gain or {}).get(name, 1.0)
            y[i:i + len(s)] += s[:len(y) - i]
    return y


def judge(notes, y):
    floor = np.median(heard.powers(np.random.default_rng(8).normal(0, 1e-4, RATE), RATE), axis=0)
    templates = {}
    for _, name, level in notes:
        alone = np.concatenate([np.zeros(RATE // 10), SOUNDS[name], np.zeros(RATE // 2)])
        templates[name, level] = heard.from_onset(heard.powers(alone, RATE), floor)
    return heard.judge(heard.powers(y, RATE), sorted(notes), templates, floor)


@unittest.skipUnless(heard, "needs numpy and scipy")
class Heard(unittest.TestCase):
    def test_a_whole_beat_passes_even_with_the_clocks_apart(self):
        report = judge(NOTES, record(NOTES, drift=1.0002))
        self.assertEqual(heard.faults(report), [], report)

    def test_two_drums_that_silence_each_other_are_caught(self):
        notes = NOTES + [(t, "tom", 100) for t, name, _ in NOTES if name == "SD"]
        report = judge(notes, record(notes, silenced=lambda t, name: name in ("SD", "tom")))
        self.assertEqual(report["SD"]["missing"], 8, report)
        self.assertEqual(report["tom"]["missing"], 8)
        self.assertEqual(report["BD"]["missing"] + report["CH"]["missing"], 0, report)

    def test_a_drum_that_stops_part_way_is_caught(self):
        report = judge(NOTES, record(NOTES, silenced=lambda t, name: name == "SD" and t > 3.8))
        self.assertEqual((report["SD"]["heard"], report["SD"]["missing"]), (4, 4), report)

    def test_a_doubtful_drum_is_settled_by_striking_with_and_without_it(self):
        rng = np.random.default_rng(4)
        strikes = lambda level, n=12: level * rng.uniform(0.98, 1.02, (n, 2, 8))
        others, quiet = np.ones((2, 8)), np.zeros((2, 8))
        quiet[:, 3] = 0.3
        for sounds, confirmed in ((True, True), (False, False)):
            every = strikes(others + quiet * sounds)
            report = {"RS": {"planned": 10, "heard": 0, "missing": 0, "unclear": 10, "off dB": None,
                             "doubt": {(("RS", 100), ("SD", 100)): 10}}}
            heard.settle(report, lambda company, drum: heard.adds(every, strikes(others), strikes(quiet, 6), 1e-9))
            self.assertEqual(heard.faults(report) == [], confirmed, report)

    def test_a_drum_far_too_quiet_is_caught(self):
        report = judge(NOTES, record(NOTES, gain={"SD": 0.1}))
        self.assertTrue(any(f.startswith("SD") for f in heard.faults(report)), report)


if __name__ == "__main__":
    unittest.main()
