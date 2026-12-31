"""A set of beats as a Bitwig project: a track for each drum, a row for each beat.

usage: ~/.venvs/midi/bin/python tools/bitwig.py FILE [BEAT ...] [--out NAME.dawproject]

FILE is what `./drumlogue set` plays. Without BEAT, all of its beats go in; the first gives the tempo.
Launching a row plays a beat as `set` does: from its first full bar, and back there after its end. The first row,
Sound, loads the kit and turns its knobs. Launch it once, before any beat.
In Bitwig, once: on each track add HW Instrument, with the drumlogue as output and the channel in the track's name.
The format is DAWproject, Bitwig's own open one: https://github.com/bitwig/dawproject
"""
import argparse
import json
import sys
import xml.etree.ElementTree as xml
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))
import drumlogue as d

SETTLE = 4.0     # quarter notes a kit is given to load before its knobs are turned
APART = 1 / 16   # and between one knob and the next


def hits_of(beat):
    """{drum: [(quarter note, level)]} for the whole beat, in order, one hit at a time on each drum."""
    found = {}
    for lane, hits in beat["clean"].items():
        for drum in d.KIT[lane]:
            for step, late, level in hits:
                at = max(0.0, (step - 1 + late) / 4)
                found.setdefault(drum, {})[at] = max(level, found.get(drum, {}).get(at, 0))
    return {drum: sorted(hits.items()) for drum, hits in found.items()}


def knobs_of(sound, box):
    """{part: [(quarter note, controller, value)]}, after the kit has loaded."""
    knobs = {part: dict(turned) for part, turned in sound.get("knobs", {}).items()}
    if "master" in sound:
        knobs.setdefault("FX", {})["master_volume"] = sound["master"]
    return {part: [(SETTLE + n * APART, box.knobs(part)[knob], value) for n, (knob, value) in enumerate(turned.items())]
            for part, turned in knobs.items() if turned}


def project(saved, names):
    """The project as XML."""
    box = d.Drumlogue(None)
    beats = {name: hits_of(saved["beats"][name]) for name in names}
    knobs = knobs_of(saved["sound"], box)
    parts = [p for p in d.PARTS if any(p in hits for hits in beats.values()) or (p == "FX" and p in knobs)]
    bpm = saved["beats"][names[0]]["bpm"]

    top = xml.Element("Project", version="1.0")
    xml.SubElement(top, "Application", name="drumlogue", version="1.0")
    transport = xml.SubElement(top, "Transport")
    xml.SubElement(transport, "Tempo", id="tempo", name="Tempo", unit="bpm", min="20", max="666", value=f"{bpm:g}")
    xml.SubElement(transport, "TimeSignature", id="meter", numerator="4", denominator="4")
    tracks = xml.SubElement(top, "Structure")

    def track(key, name, kind, **channel):
        one = xml.SubElement(tracks, "Track", id=key, name=name, contentType=kind, loaded="true")
        strip = xml.SubElement(one, "Channel", id=f"{key}-channel", audioChannels="2", solo="false", **channel)
        xml.SubElement(strip, "Volume", id=f"{key}-volume", name="Volume", unit="linear", min="0", max="2", value="1")

    for part in parts:
        track(part, f"{d.FULL.get(part, 'effects')}, channel {box.channel(part) + 1}", "notes",
              role="regular", destination="master-channel")
    track("master", "Master", "audio notes", role="master")
    xml.SubElement(xml.SubElement(top, "Arrangement", id="arrangement"), "Lanes", id="song", timeUnit="beats")
    scenes = xml.SubElement(top, "Scenes")

    def row(key, name):
        scene = xml.SubElement(scenes, "Scene", id=key, name=name)
        return xml.SubElement(scene, "Lanes", id=f"{key}-lanes", timeUnit="beats")

    def clip(lanes, key, part, name, length, **loop):
        slot = xml.SubElement(lanes, "ClipSlot", id=f"{key}-{part}", track=part, hasStop="true")
        return xml.SubElement(slot, "Clip", name=name, time="0", duration=f"{length:g}", **loop)

    lanes = row("sound", "Sound")
    for part in parts:
        turns = knobs.get(part, [])
        loads = part == parts[0]                    # any channel will do for the kit
        inside = xml.SubElement(clip(lanes, "sound", part, "Sound", 8, playStart="0"), "Lanes", id=f"sound-in-{part}")
        changes = [(0.0, {"expression": "programChange"}, d.program(saved["sound"]["kit"]))] if loads else []
        changes += [(at, {"expression": "channelController", "controller": str(cc)}, value) for at, cc, value in turns]
        for n, (at, what, value) in enumerate(changes):
            points = xml.SubElement(inside, "Points", id=f"sound-{part}-{n}", unit="normalized")
            xml.SubElement(points, "Target", channel=str(box.channel(part)), **what)
            xml.SubElement(points, "RealPoint", time=f"{at:g}", value=f"{value / 127:.6f}", interpolation="hold")

    for name in names:
        beat = saved["beats"][name]
        start, end = 4 * d.full_from(beat), 4 * beat["bars"]
        lanes = row(f"beat-{name}", f"Beat {name}")
        for part in parts:                          # a drum that isn't in this beat gets an empty slot, which stops it
            hits = beats[name].get(part)
            if not hits:
                xml.SubElement(lanes, "ClipSlot", id=f"beat-{name}-{part}", track=part, hasStop="true")
                continue
            notes = xml.SubElement(clip(lanes, f"beat-{name}", part, f"{name} {d.FULL[part]}", end - start,
                                        playStart=f"{start:g}", loopStart=f"{start:g}", loopEnd=f"{end:g}"),
                                   "Notes", id=f"beat-{name}-{part}-notes")
            held = d.HELD.get(part, d.SHORT) * bpm / 60
            for (at, level), after in zip(hits, [at for at, _ in hits[1:]] + [end]):
                xml.SubElement(notes, "Note", time=f"{at:.6f}", duration=f"{min(held, after - at):.6f}",
                               channel=str(box.channel(part)), key=str(box.note(part)), vel=f"{level / 127:.6f}", rel="0")
    return top


def write(top, out):
    about = xml.Element("MetaData")
    xml.SubElement(about, "Title").text = out.stem
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, what in (("metadata.xml", about), ("project.xml", top)):
            z.writestr(name, xml.tostring(what, encoding="UTF-8", xml_declaration=True))


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("file", type=Path)
    p.add_argument("beats", nargs="*")
    p.add_argument("--out", type=Path)
    a = p.parse_args(argv)
    saved = json.loads(a.file.read_text())
    names = a.beats or list(saved["beats"])
    if missing := [n for n in names if n not in saved["beats"]]:
        sys.exit(f"Not in {a.file.name}: {', '.join(missing)}. It has {', '.join(saved['beats'])}.")
    out = a.out or Path.home() / "Downloads" / f"{a.file.stem}.dawproject"
    write(project(saved, names), out)
    print(f"{out}: beats {', '.join(names)}")


if __name__ == "__main__":
    main()
