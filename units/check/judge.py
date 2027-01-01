#!/usr/bin/env python3
"""Says in plain words whether a unit is light enough, and rests when nobody is playing. Used by check/inside.sh.
   judge.py <facts> <what the player printed> <what was counted> [<the same two from the left-on run>]"""
import json, sys

CALLS = {120: "starts a thread of its own", 435: "starts a thread of its own", 190: "starts a program", 2: "starts a program",
         104: "sets a timer", 257: "sets a timer", 4: "writes", 5: "opens a file", 322: "opens a file", 3: "reads a file",
         6: "closes a file", 45: "asks for more memory", 192: "asks for more memory", 91: "hands memory back", 125: "changes memory",
         162: "sleeps", 265: "sleeps", 407: "sleeps"}


def read(said, counted):
    names, problems, info = {}, [], {"tiny": 0}
    for line in open(said):
        word, _, rest = line.rstrip("\n").partition(" ")
        if word == "name":
            n, kind, what = rest.split(" ", 2)
            names[int(n)] = (kind, what)
        elif word == "problem":
            problems.append(rest)
        else:
            info[word] = rest or True
    counts, calls, whole = {}, {}, False
    for line in open(counted):
        w = line.split()
        if w[0] == "count":
            counts[int(w[1])] = tuple(map(int, w[2:]))
        elif w[0] == "call":
            calls[int(w[1])] = int(w[2])
        whole = whole or w[0] == "end"
    if not problems and not (whole and "played" in info):
        problems.append("It crashed, or never finished")
    return names, counts, calls, problems, info


def main(facts, said, counted, said_on=None, counted_on=None):
    m = json.load(open(facts))
    f = {k: v["value"] for group in ("facts", "limits") for k, v in m[group].items()}
    block = f["clock_mhz"] * 1e6 * f["block_frames"] / f["sample_rate"]        # the chip's whole time for one block
    percent = lambda steps, blocks=1: 100 * steps * f["cycles_per_step"] / blocks / block
    names, counts, calls, problems, info = read(said, counted)
    print(f"\n{info.get('unit', 'This file')} ({info.get('kind', '?')})")

    # Nobody playing. For each way it was left: the second from which it stayed under the limit.
    left = {}
    for n, (kind, what) in names.items():
        if kind == "rest" and n in counts:
            second, after = what.split(" ", 1)
            left.setdefault(after, []).append((int(second), percent(counts[n][1], counts[n][0])))
    idle, slowest, slow_after, restless = 0, 0, "", []
    for after, seconds in left.items():
        over = [s for s, p in seconds if p > f["rest_percent"]]
        idle = max(idle, seconds[-1][1])
        took = over[-1] + 1 if over else 0
        if took == len(seconds):
            restless.append((seconds[-1][1], after))
        elif took > slowest:
            slowest, slow_after = took, after
    if left and restless:
        worst, after = max(restless)
        print(f"  Nobody playing   FAIL   still using about {worst:.1f}% after: {after}")
        problems.append(f"It never rests ({len(restless)} of the {len(left)} ways it was left). Use lib/Rest.h")
    elif left:
        print(f"  Nobody playing   ok     about {idle:.2f}%. Rests within {max(1, slowest)} s" + (f", slowest after: {slow_after}" if slowest > 1 else ""))

    if said_on:
        n2, c2, calls2, p2, _ = read(said_on, counted_on)
        problems += [p + ", when left on" for p in p2]
        for k, v in calls2.items():
            calls[k] = calls.get(k, 0) + v
        per = [c2[n][1] / c2[n][0] / 1000 for n, (kind, _) in sorted(n2.items()) if kind == "left" and n in c2]
        ends = [c2[n][1] / c2[n][0] for n, (kind, _) in sorted(n2.items()) if kind in ("before", "after") and n in c2]
        if per and len(ends) == 2:
            grew = per[-1] > per[0] * 1.05 + 20 or ends[1] > ends[0] * 1.05 + 20
            print(f"  Left on          {'FAIL' if grew else 'ok'}     {float(info_hours(said_on)):g} hours. About {percent(per[0]):.2f}% at the start, {percent(per[-1]):.2f}% at the end")
            if grew:
                problems.append("It works harder the longer it is left on")

    load = {what: (percent(counts[n][1], counts[n][0]), percent(counts[n][2])) for n, (kind, what) in names.items() if kind == "load" and n in counts}
    if load:
        mean = max(load, key=lambda w: load[w][0]); peak = max(load, key=lambda w: load[w][1])
        bad_mean, bad_peak = load[mean][0] > f["average_percent"], load[peak][1] > f["worst_percent"]
        print(f"  Played hard      {'FAIL' if bad_mean or bad_peak else 'ok'}     about {load[mean][0]:.1f}% on average ({mean}), {load[peak][1]:.1f}% in the worst moment")
        if bad_mean: problems.append(f"Too heavy: the limit is {f['average_percent']}% on average")
        if bad_peak: problems.append(f"Too heavy in its worst moment: the limit is {f['worst_percent']}%")

    if calls:
        seen = sorted({CALLS.get(k, f"asks the system for something (call {k})") for k in calls})
        print(f"  Behind your back FAIL   {', '.join(seen)}")
        problems.append("While it plays, it " + ", ".join(seen))
    elif load:
        print("  Behind your back ok     no threads, timers, files or extra memory")
    if int(info["tiny"]):
        print(f"  Note: {info['tiny']} values too tiny to hear came out. They can be slow on the real chip")

    if problems:
        print("REFUSED\n" + "\n".join(f"  - {p}" for p in problems))
        return 1
    print("PASSED. These are estimates, worked out without a drumlogue. They don't prove a temperature.")
    return 0


def info_hours(said):
    return next((l.split()[1] for l in open(said) if l.startswith("hours ")), 0)


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
