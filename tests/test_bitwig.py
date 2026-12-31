import itertools
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))
sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))
import bitwig
import drumlogue as d

SAVED = {
    "sound": {"kit": "D13", "knobs": {"CH": {"decay": 40, "level": 100}, "BD": {"decay": 70}}, "master": 90},
    "beats": {
        "9": {"bpm": 128.57, "bars": 4, "clean": {
            "kick": [[1, 0, 127], [9, 0, 110], [17, 0, 127], [33, 0, 127], [49, 0, 127], [64, 0, 60]],
            "snare": [[21, 0, 110], [37, 0, 110], [53, 0, 110]], "rim": [[23, 0, 95]],
            "hat": [[s, 0, 60 + s % 4] for s in range(17, 65)]}},
        "2": {"bpm": 120, "bars": 2, "clean": {
            "kick": [[1, 0, 127], [17, 0.25, 127]], "snare": [[5, 0, 110], [21, 0, 110]], "hat": [[3, 0, 80]]}}}}


def played(name, bars):
    """What `set` plays of one beat: (quarter note, channel, note, level)."""
    box, step = d.Drumlogue(None), 60 / 128.57 / 4
    events = d.set_events(SAVED, name, 0, lambda: None, lambda: 0, lambda _: None, bars=bars, tempo=lambda: 128.57)
    return sorted((round(at / step / 4, 3), box.channel(drum), box.note(drum), level) for at, drum, level in events)


def launched(top, name, bars):
    """What a row plays, by Bitwig's rules: from playStart, and round from loopStart to loopEnd."""
    out = []
    for clip in top.iterfind(f".//Scene[@id='beat-{name}']//Clip"):
        start, first, last = (float(clip.get(k)) for k in ("playStart", "loopStart", "loopEnd"))
        for turn in itertools.count():
            begins = turn * (last - first)
            if begins >= bars * 4:
                break
            for note in clip.iter("Note"):
                at = float(note.get("time"))
                if first <= at < last and begins + at - start < bars * 4:
                    out.append((round(begins + at - start, 3), int(note.get("channel")), int(note.get("key")),
                                round(float(note.get("vel")) * 127)))
    return sorted(out)


class Bitwig(unittest.TestCase):
    def setUp(self):
        d.wait_until, self.was = lambda when: None, d.wait_until
        self.top = bitwig.project(SAVED, ["9", "2"])

    def tearDown(self):
        d.wait_until = self.was

    def test_a_row_plays_what_set_plays(self):
        for name in ("9", "2"):
            self.assertEqual(launched(self.top, name, 10), played(name, 10))
            self.assertTrue(played(name, 10))

    def test_a_drum_that_is_not_in_a_beat_is_stopped(self):
        slot = self.top.find(".//Scene[@id='beat-2']//ClipSlot[@track='RS']")
        self.assertEqual((slot.get("hasStop"), len(slot)), ("true", 0))

    def test_no_hit_runs_into_the_next(self):
        for notes in self.top.iter("Notes"):
            ends = 0
            for note in notes:
                self.assertGreaterEqual(float(note.get("time")), ends - 1e-6)
                ends = float(note.get("time")) + float(note.get("duration"))

    def test_the_sound_row_has_every_knob(self):
        sent = {(int(t.get("channel")), int(t.get("controller", -1)))
                for t in self.top.iterfind(".//Scene[@id='sound']//Target")}
        box = d.Drumlogue(None)
        wanted = {(box.channel(part), box.knobs(part)[knob]) for part, knob in
                  (("CH", "decay"), ("CH", "level"), ("BD", "decay"), ("FX", "master_volume"))}
        self.assertEqual(sent, wanted | {(0, -1)})   # -1 is the kit


if __name__ == "__main__":
    unittest.main()
