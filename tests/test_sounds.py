"""Finding the sounds, on made-up beats where it is known what plays and when."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))

try:
    import numpy as np
    import sounds
except ImportError:
    sounds = None

RATE = 1000
BAR = 1.9
HZ = [60, 150, 300, 600, 1200, 2400, 5000, 9000, 14000]


def shape(peaks, decay):
    """One made-up drum: how strong in each band, and how long (seconds to fall 60 dB)."""
    level = np.full(len(HZ), 1e-6)
    for hz, db in peaks:
        level += 10 ** ((db - 12 * np.abs(np.log2(np.array(HZ) / hz))) / 10)
    t = np.arange(int(0.6 * RATE)) / RATE
    return level[:, None] * 10 ** (-6 * t / decay)[None, :]


KIT = {"kick": shape([(60, 0)], 0.25), "snare": shape([(300, -8), (2400, -10)], 0.2),
       "hat": shape([(9000, -18)], 0.05), "open": shape([(9000, -18)], 0.6), "rim": shape([(1200, -14)], 0.04),
       "tone": shape([(600, -12)], 0.12)}


def beat(bars, seed=0):
    """bars is a list of {drum: steps}. Returns power, the bar starts, and what is where."""
    rng = np.random.default_rng(seed)
    starts = [0.5 + i * BAR for i in range(len(bars))]
    power = 1e-7 * rng.random((len(HZ), int((starts[-1] + BAR + 1) * RATE))) + 1e-9
    for start, one in zip(starts, bars):
        for name, steps in one.items():
            for s in steps:
                i = int((start + (s - 1) * BAR / 16) * RATE)
                sound = KIT[name] * 10 ** (rng.normal(0, 0.6) / 10)
                n = min(sound.shape[1], power.shape[1] - i)
                power[:, i:i + n] += sound[:, :n]
    return power, starts


FIVE = {"kick": (1, 8, 9), "snare": (5, 13), "hat": (1, 3, 5, 7, 9, 11, 13), "open": (15,), "rim": (4, 12)}


def study(bars):
    power, starts = beat(bars)
    return sounds.study(power, RATE, HZ, starts, BAR)


def match(found, bars, name):
    """How well the best found sound agrees with where this drum really is: 1 is exactly."""
    real = np.array([s + 1 in bar.get(name, ()) for bar in bars for s in range(16)])
    scores = [2 * (found["on"][:, k] & real).sum() / max(1, found["on"][:, k].sum() + real.sum())
              for k in range(found["on"].shape[1])]
    return max(scores)


@unittest.skipUnless(sounds, "needs numpy")
class Sounds(unittest.TestCase):
    def test_it_counts_the_sounds_for_itself(self):
        for names in (("kick", "hat"), ("kick", "snare", "hat"), tuple(FIVE)):
            bars = [{n: FIVE[n] for n in names}] * 24
            found = study(bars)
            self.assertEqual(len(found["sounds"]), len(names), (names, found["sounds"]))
            for n in set(names) - {"rim"}:
                self.assertGreater(match(found, bars, n), 0.9, (names, n))

    # Known limit: this snare is as loud as the rim even in the rim's own band, and is never heard without that
    # part of itself, so nothing in the loudness says whether the rim is in it.
    @unittest.expectedFailure
    def test_a_quiet_sound_inside_a_louder_ones_bands(self):
        bars = [{n: FIVE[n] for n in FIVE}] * 24
        self.assertGreater(match(study(bars), bars, "rim"), 0.9)

    def test_a_drum_struck_harder_is_not_taken_for_two(self):
        rng = np.random.default_rng(2)
        plain = KIT["snare"][:, :40].mean(1)
        hits = plain * 10 ** (rng.uniform(-6, 6, 30) / 10)[:, None] * 10 ** (rng.normal(0, 0.4, (30, len(HZ))) / 10)
        more, extra = sounds.joined(hits)
        self.assertLessEqual(more.sum(), 1)

    def test_a_quiet_rim_under_a_louder_snare_is_found(self):
        rng = np.random.default_rng(3)
        snare, rim = KIT["snare"][:, :40].mean(1), KIT["rim"][:, :40].mean(1)
        under = np.arange(32) % 4 == 3
        hits = snare * 10 ** (rng.uniform(-3, 3, 32) / 10)[:, None] + rim * under[:, None]
        more, extra = sounds.joined(hits * 10 ** (rng.normal(0, 0.4, (32, len(HZ))) / 10))
        self.assertEqual(more.tolist(), under.tolist())
        self.assertEqual(HZ[int(np.argmax(extra))], 1200)

    def test_two_sounds_on_one_hit_are_split_when_one_is_also_heard_alone(self):
        bars = [{"kick": (1, 9), "snare": (5, 13), "tone": (5, 13), "hat": (3, 7, 11, 15)},
                {"kick": (1, 9), "snare": (5, 13), "tone": (5, 11), "hat": (3, 7, 11, 15)}] * 12
        found = study(bars)
        self.assertGreater(match(found, bars, "tone"), 0.85, found["sounds"])
        self.assertGreater(match(found, bars, "snare"), 0.85)

    def test_a_rim_under_some_of_a_snares_hits_shows_up_in_the_whole_beat(self):
        KIT["soft rim"] = shape([(1200, -20)], 0.04)
        bars = [{"kick": (1, 9), "snare": (5, 13), "hat": (3, 7, 11, 15),
                 **({"soft rim": (13,)} if i % 2 else {})} for i in range(24)]
        found = study(bars)
        extra = [s["joined"] for s in found["sounds"] if "joined" in s and 1200 in s["joined"]["in Hz"]]
        apart = match(found, bars, "soft rim") > 0.9                # found as a sound of its own, or as joining one
        self.assertTrue(apart or any(j["steps"] == [13] and j["times"] == 12 for j in extra), found["sounds"])

    def test_an_open_hat_is_told_from_a_closed_one(self):
        bars = [{"kick": (1, 9), "hat": (1, 3, 5, 7, 9, 11, 13), "open": (15,)}] * 24
        found = study(bars)
        kinds = [s.get("kind") for s in found["sounds"]]
        self.assertGreater(match(found, bars, "open"), 0.85, found["sounds"])
        self.assertGreater(match(found, bars, "hat"), 0.85, kinds)

    def test_a_snares_fizz_is_not_called_an_open_hat(self):
        KIT["fizz"] = shape([(9000, -14)], 0.6)
        bars = [{"kick": (1, 9), "snare": (5, 13), "fizz": (5, 13), "hat": (3, 7, 11, 15)},
                {"kick": (1, 9), "snare": (5, 13), "fizz": (5, 13), "hat": (1, 3, 7, 11)}] * 12
        found = study(bars)
        self.assertNotIn("open", [s.get("kind") for s in found["sounds"]], found["sounds"])

    def test_a_change_of_pattern_is_noticed_and_a_steady_one_is_not(self):
        one = {"kick": (1, 8, 9), "snare": (5, 13), "hat": (1, 3, 5, 7, 9, 11, 13, 15)}
        four = {"kick": (1, 5, 9, 13), "snare": (5, 13), "hat": (1, 3, 5, 7, 9, 11, 13, 15)}
        gone = {"kick": (1, 5, 9, 13), "hat": (1, 3, 5, 7, 9, 11, 13, 15)}
        found = study([one] * 16 + [four] * 8 + [gone] * 8 + [one] * 8)
        self.assertEqual([p["bars"][0] for p in found["sections"]], [1, 17, 25, 33], found["sections"])
        self.assertEqual(len(study([one] * 24)["sections"]), 1)


    def test_a_patchy_sound_does_not_hide_a_change(self):
        rng = np.random.default_rng(5)
        grid = np.zeros((64 * 16, 3), bool)
        for b in range(64):
            grid[b * 16 + np.array([0, 8]), 0] = True
            if 20 <= b < 44:
                grid[b * 16 + np.array([4, 12]), 1] = True
            grid[b * 16 + rng.choice(16, 6, replace=False), 2] = True
        self.assertEqual([a for a, _ in sounds.sections(grid, 64)], [0, 20, 44])


if __name__ == "__main__":
    unittest.main()
