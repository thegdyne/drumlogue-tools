"""Writes source/capsules/drum-player/DrumlogueMap.h from the drumlogue tool's map.json and kit.json.
    python3 tools/drums/make_map.py <folder of the drumlogue tool>"""
import json
import sys
from pathlib import Path

tool = Path(sys.argv[1])
found, kit = (json.loads((tool / name).read_text()) for name in ("map.json", "kit.json"))
notes = found["single"]["notes"]
parts = found["multi"]["parts"]
number = {p["name"]: p["part"] - 1 for p in parts}
lines = ['#pragma once', '', '#include <array>', '',
         '// Made by tools/drums/make_map.py from the drumlogue tool\'s map.json and kit.json. Do not edit.',
         '// The numbers are from midi.guide (pencilresearch/midi, CC BY-SA 4.0).',
         'namespace capsule::drumlogue', '{',
         'struct Part { const char* name; int channel, note; };   // channels from 0; a note of -1 has none',
         'struct Knob { int part; const char* name; int cc; };', 'struct Lane { const char* name; int part; };', '',
         f'inline constexpr std::array<Part, {len(parts)}> parts {{ {{']
lines += [f'    {{ "{p["name"]}", {p["part"] - 1}, {60 if p["name"] == "MULTI" else notes.get(p["name"], -1)} }},' for p in parts]
knobs = [(p["part"] - 1, name, cc) for p in parts for name, cc in p["cc"].items()]
lines += ['} };', '', f'inline constexpr std::array<Knob, {len(knobs)}> knobs {{ {{']
lines += [f'    {{ {p}, "{name}", {cc} }},' for p, name, cc in knobs]
lanes = [(lane, number[drum]) for lane, drums in kit.items() if isinstance(drums, list) for drum in drums]
lines += ['} };', '', '// Which drums play each lane of a beat.', f'inline constexpr std::array<Lane, {len(lanes)}> lanes {{ {{']
lines += [f'    {{ "{lane}", {part} }},' for lane, part in lanes]
lines += ['} };', '}', '']
(Path(__file__).parents[2] / "source/capsules/drum-player/DrumlogueMap.h").write_text("\n".join(lines))
