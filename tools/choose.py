"""Ranks the measured kits for crisp hats that can be heard, and a tight kick.

    python3 tools/choose.py [how many]
"""
import json
import statistics
import sys
from pathlib import Path

measured = json.loads((Path(__file__).parent.parent / "docs" / "kits.json").read_text())
NEEDED = ("BD", "SD", "CH", "OH")  # what the grooves play
WEIGHTS = {"hat highs": 1.0, "hat level": 1.0, "hat short": 0.5, "kick short": 1.0}


def figures(kit):
    kick, hat = kit["BD"]["127"], kit["CH"]["127"]
    return {"hat highs": hat["highs"], "hat level": hat["loud"] - kick["loud"],
            "hat short": -hat["length"], "kick short": -kick["length"]}


fit = {name: figures(kit) for name, kit in measured.items() if all(kit[p]["127"]["heard"] for p in NEEDED)}
spread = {f: (statistics.mean(v[f] for v in fit.values()), statistics.pstdev(v[f] for v in fit.values()))
          for f in WEIGHTS}
score = {name: sum(w * (v[f] - spread[f][0]) / spread[f][1] for f, w in WEIGHTS.items()) for name, v in fit.items()}

if __name__ == "__main__":
    ranked = sorted(score, key=score.get, reverse=True)
    print("kit  place  score  hat above 6 kHz  hat under kick  hat length  kick length")
    how_many = int(sys.argv[1]) if len(sys.argv) > 1 else 10
    for name in ranked[:how_many] + [n for n in ("A01", "A02", "B14", "D13") if n in ranked[how_many:]]:
        v = fit[name]
        print(f"{name}  {ranked.index(name) + 1:5}  {score[name]:5.2f}  {v['hat highs']:15.0%}  "
              f"{-v['hat level']:11.1f} dB  {-v['hat short']:8.2f} s  {-v['kick short']:9.2f} s")
