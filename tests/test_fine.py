"""The close measuring, on made-up drums whose attack, ring and pitch are known."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))

try:
    import numpy as np
    from scipy.signal import butter, sosfilt
    import fine
    import capture
except ImportError:
    fine = capture = None

RATE = 48000
AT = RATE // 10


def time(seconds):
    return np.arange(int(seconds * RATE)) / RATE


def fall(t, seconds):
    """Down 60 dB in so many seconds."""
    return 10 ** (-3 * t / seconds)


def placed(left, right=None):
    y = np.stack([left, left if right is None else right], 1)
    out = np.concatenate([np.zeros((AT, 2)), y, np.zeros((RATE // 2, 2))])
    return out + np.random.default_rng(9).normal(0, 1e-5, out.shape)


def noise(t, low, seed=1):
    sos = butter(4, low, "highpass", fs=RATE, output="sos")
    return sosfilt(sos, np.random.default_rng(seed).normal(0, 0.3, len(t)))


def kick(attack=0.0005, ring=0.5):
    t = time(0.8)
    hz = 50 + 110 * np.exp(-t / 0.03)
    y = np.sin(2 * np.pi * np.cumsum(hz) / RATE) * fall(t, ring)
    return placed(0.6 * y * np.minimum(1, t / attack))


def snare(attack=0.0005, ring=0.35, room=False):
    t = time(1.0)
    y = 0.3 * np.sin(2 * np.pi * 190 * t) * fall(t, 0.2) + 0.5 * noise(t, 3000) * fall(t, ring)
    y *= np.minimum(1, t / attack)
    if not room:
        return placed(y)
    later = np.clip((t - 0.02) / 0.02, 0, 1) * fall(t, 1.4) * 0.07
    return placed(y + noise(t, 1000, 2) * later, y + noise(t, 1000, 3) * later)


def track(seed, late=0.0, speed=1.0):
    """A minute and a half of one looped bar, with drums coming in and dropping out, as two loudness curves."""
    rng = np.random.default_rng(seed)
    second, bar = 1000, 1.867
    out = [rng.random(int(100 * second)) * 0.02 for _ in range(2)]
    for n in range(48):
        for band, steps, on in ((0, (0, 7, 8), 4 <= n < 44), (1, (4, 12), 14 <= n < 30 or 36 <= n < 44)):
            for s in steps if on else ():
                at = int(((n + s / 16) * bar * speed + late) * second)
                if 0 <= at < len(out[band]) - 100:
                    out[band][at:at + 100] += np.exp(-np.arange(100) / 30)
                    if band == 0:
                        out[1][at:at + 100] += 0.4 * np.exp(-np.arange(100) / 30)
    return out


@unittest.skipUnless(capture, "needs numpy and scipy")
class LiningUp(unittest.TestCase):
    def test_a_repeating_beat_is_placed_by_where_its_drums_come_in(self):
        for late, speed in ((0.0, 1.0), (11.2, 1.0), (-3.7, 1.0), (0.4, 1.0005)):
            times, shifts, agree = capture.line_up(track(2, late, speed), track(1))
            point = capture.CURVE_HOP / capture.CURVE_RATE      # the made-up curves have 1000 points to their second
            want = (late + times / point / 1000 * (speed - 1)) * 1000 * point
            self.assertLess(np.abs(shifts - want).max(), 0.02, (late, speed, shifts))
            self.assertGreater(agree, 0.8)


@unittest.skipUnless(fine, "needs numpy and scipy")
class Fine(unittest.TestCase):
    def rise(self, y, band="all"):
        return fine.measure(y, RATE, AT, 0.6)["attack"][band]["rise ms"]

    def test_a_sharp_attack_comes_back_sharp_and_a_slow_one_slow(self):
        self.assertLess(self.rise(snare(0.0005), "high"), 2)
        self.assertGreater(self.rise(snare(0.012), "high"), 6)
        self.assertLess(self.rise(snare(0.0005)), 3)
        self.assertGreater(fine.measure(snare(0.0005, ring=0.05), RATE, AT, 0.6)["attack"]["high"]["stands out"],
                           fine.measure(snare(0.02, ring=0.05), RATE, AT, 0.6)["attack"]["high"]["stands out"] + 3)

    def test_the_ring_is_the_length_it_was_made(self):
        for ring in (0.1, 0.35):
            got = fine.measure(snare(ring=ring), RATE, AT, 0.6)["splash"]["rings s"]
            self.assertAlmostEqual(got, ring, delta=0.2 * ring)

    def test_the_kicks_pitch_drop_is_followed(self):
        got = fine.measure(kick(), RATE, AT, 0.6)["pitch"]
        self.assertGreater(got["start Hz"], 100)
        self.assertAlmostEqual(got["settles Hz"], 50, delta=4)

    def test_overtones_are_found(self):
        found = [o["Hz"] for o in fine.measure(snare(), RATE, AT, 0.6)["overtones"]]
        self.assertTrue(any(abs(f - 190) < 10 for f in found), found)

    def test_a_room_is_told_from_a_dry_splash(self):
        self.assertEqual(fine.measure(snare(), RATE, AT, 0.8)["splash"]["reverb"], "no sign")
        self.assertEqual(fine.measure(snare(room=True), RATE, AT, 0.8)["splash"]["reverb"], "likely")

    def test_the_close_curves_keep_the_bands_the_sides_and_a_sharp_start(self):
        y = np.zeros((RATE // 2, 2))
        t = np.arange(RATE // 4) / RATE
        y[RATE // 8:RATE // 8 + len(t), 0] = 0.5 * np.sin(2 * np.pi * 9000 * t)
        got = fine.curves(y, RATE)
        self.assertEqual(got.shape[:2], (2, 34))
        self.assertGreaterEqual(int((fine.CLOSE[:-1] >= 5000).sum()), 10)
        band = int(np.searchsorted(fine.CLOSE, 9000)) - 1
        self.assertEqual(int(np.argmax(got[0].max(1))), band)
        self.assertGreater(got[1].max(), -20)                 # only one side sounds, so the sides hold it too
        rose = np.argmax(got[0, band] > got[0, band].max() - 20) * 0.0005
        self.assertAlmostEqual(float(rose), 0.125, delta=0.002)

    def test_a_steady_hiss_is_not_heard_as_a_click(self):
        y = kick(attack=0.004)
        y += np.random.default_rng(3).normal(0, 0.004, y.shape)
        got = fine.measure(y, RATE, AT, 0.6)["attack"]
        self.assertNotIn("air", got)
        self.assertIn("low", got)

    def test_a_hit_with_another_right_behind_it_is_still_measured(self):
        for length in (0.02, 0.06, 0.12):
            self.assertIn("rings s", fine.measure(snare(), RATE, AT, length)["splash"])

    def test_where_the_hit_starts(self):
        for y in (kick(), snare()):
            found = fine.onset(y.mean(1), RATE, AT + 400)
            self.assertAlmostEqual((found - AT) / RATE * 1000, 0, delta=1.5)


if __name__ == "__main__":
    unittest.main()
