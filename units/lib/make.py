#!/usr/bin/env python3
"""Makes Drumlogue.h from machine.json. With --check, only says whether it is up to date."""
import json, pathlib, sys
here = pathlib.Path(__file__).parent
m = json.loads((here / "machine.json").read_text())
camel = lambda s: s.split("_")[0] + "".join(w.title() for w in s.split("_")[1:])
out = ["#pragma once", "/* Made by make.py from machine.json. Change it there, not here. */", "", "namespace drumlogue {"]
for group in ("facts", "limits"):
    out += ["", f"/* {group.title()} */"]
    for name, f in m[group].items():
        out.append(f"constexpr float {camel(name)} = {float(f['value'])}f; /* {(f['unit'] + ', ') if f['unit'] else ''}{m['grades'][f['grade']]} */")
out += ["", "}  // namespace drumlogue", ""]
text, path = "\n".join(out), here / "Drumlogue.h"
if "--check" in sys.argv:
    sys.exit(0 if path.exists() and path.read_text() == text else "Drumlogue.h is out of date: run units/lib/make.py")
path.write_text(text)
