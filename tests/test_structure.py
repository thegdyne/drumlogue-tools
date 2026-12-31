"""A track's structure from its hits, on a made-up track with mistakes put in."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))
import structure

A, B = (1, 3, 5, 8, 9, 13), (1, 4, 6, 8, 9, 13)


def track(bars):
    hits = {"kick": [], "snare": [], "hat": []}
    for b, bar in enumerate(bars, 1):
        for lane, steps in bar.items():
            hits[lane] += [{"bar": b, "step": s, "late": 0.1, "level_db": -12.0 if s % 2 == 0 else -6.0,
                            "velocity": 100, "bright_hz": 80} for s in steps]
    return {"bpm": 128.0, "hits": hits}


def made():
    """8 bars of kick, 16 with hats, 16 with snare, 8 without it, 8 with it."""
    bars = []
    for i in range(56):
        bar = {"kick": (1, 5, 9, 13) if i < 8 else (A, B)[i % 2]}
        if i >= 8:
            bar["hat"] = tuple(range(1, 17, 2)) + (4,)
        if 24 <= i < 40 or i >= 48:
            bar["snare"] = (5, 13)
        bars.append(bar)
    return bars


def steps(beat, lane, bar):
    return tuple(at - bar * 16 for at, _, _ in beat["clean"][lane] if bar * 16 < at <= bar * 16 + 16)


class Structure(unittest.TestCase):
    def test_a_clean_track_comes_back_as_it_is(self):
        bars = made()
        beat = structure.build(track(bars))
        self.assertEqual(beat["bars"], 56)
        for i, bar in enumerate(bars):
            for lane in ("kick", "snare", "hat"):
                self.assertEqual(steps(beat, lane, i), tuple(sorted(bar.get(lane, ()))), (i, lane))

    def test_mistakes_are_taken_out_and_a_fill_before_a_new_section_stays(self):
        bars = made()
        bars[12] = {**bars[12], "kick": A + (15,), "snare": (7,)}        # a stray hit, and one out of nowhere
        bars[30] = {**bars[30], "hat": bars[30]["hat"][:-2]}            # two hats missed
        bars[23] = {**bars[23], "hat": (9, 11, 13, 15)}                 # a fill, the last bar of eight
        beat = structure.build(track(bars))
        self.assertEqual(steps(beat, "kick", 12), A)
        self.assertEqual(steps(beat, "snare", 12), ())
        self.assertEqual(len(steps(beat, "hat", 30)), 9)
        self.assertEqual(steps(beat, "hat", 23), (9, 11, 13, 15))

    def test_a_quiet_hit_often_missed_is_put_back(self):
        bars = made()
        for i in range(9, 40, 4):
            bars[i] = {**bars[i], "kick": tuple(s for s in B if s != 6)}
        beat = structure.build(track(bars))
        self.assertEqual(steps(beat, "kick", 9), B)

    def test_every_hit_is_on_the_grid_with_its_usual_strength(self):
        beat = structure.build(track(made()))
        self.assertEqual({late for lane in beat["clean"].values() for _, late, _ in lane}, {0.0})
        level = {(at - 1) % 16 + 1: v for at, _, v in beat["clean"]["hat"]}
        self.assertEqual(level[1], 127)
        self.assertLess(level[4], 80)


if __name__ == "__main__":
    unittest.main()
