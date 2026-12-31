"""Decides which hits play in each bar. It knows nothing about any drum machine: bar and setting in, hits out.

A beat is {lane: [[step, late, level], ...]} over some bars of 16 steps, as measured. The lanes in KEEP are
played exactly as measured. The others are the smaller hits: every one that comes out is a measured hit, on its
own step, with its own lateness and level. Nothing is left to chance: the same beat, bar number and setting
always give the same hits.

busy  1  only the smaller hits that every measured bar has
      2  those that at least three bars in four have
      3  a measured bar's own hits
      4  and those of a second measured bar, where the first has nothing
      5  and every other step any measured bar uses

Locked, the smaller hits of every bar are those of the one measured bar most like the others. Not locked,
the first time through, each bar is its own. After that, every second bar takes the second half of another
measured bar, a different one each time through.
"""

STEPS = 16
KEEP = ("kick", "snare")
LEAST, USUAL, MOST = 1, 3, 5


def small_hits(beat, bars):
    """The smaller hits of each measured bar, as {step: (lane, late, level)}. One to a step."""
    found = [{} for _ in range(bars)]
    for lane, hits in beat.items():
        if lane in KEEP:
            continue
        for at, late, level in hits:
            which, step = divmod(at - 1, STEPS)
            if step not in found[which] or level > found[which][step][2]:
                found[which][step] = (lane, late, level)
    return found


def typical(measured):
    """Which measured bar is most like all the others."""
    steps = [{(step, hit[0]) for step, hit in m.items()} for m in measured]
    return min(range(len(steps)), key=lambda n: sum(len(steps[n] ^ other) for other in steps))


def bar(beat, number, busy, bars, locked=False):
    """Bar number (from 0, and on for ever) as [(steps from the start of the bar, lane, level)], in order."""
    measured = small_hits(beat, bars)
    turn, place = divmod(number, bars)
    now = place  # which measured bar the kick and snare come from
    if locked:
        turn, place = 0, typical(measured)
    other = (place + 1 + (turn - 1) % (bars - 1)) % bars if bars > 1 else place  # never the bar itself
    own = dict(measured[place])
    if turn and place % 2:
        half = STEPS // 2
        own = {s: h for s, h in own.items() if s < half}
        own.update({s: h for s, h in measured[other].items() if s >= half})

    if busy <= 2:
        needed = bars if busy == 1 else bars * 3 / 4
        often = lambda step, lane: sum(step in m and m[step][0] == lane for m in measured)
        own = {s: h for s, h in own.items() if often(s, h[0]) >= needed}
    if busy >= 4:
        for step, hit in measured[other].items():
            own.setdefault(step, hit)
    if busy >= 5:
        for ahead in range(bars):
            for step, hit in measured[(other + ahead) % bars].items():
                own.setdefault(step, hit)

    out = [(step + late, lane, level) for step, (lane, late, level) in own.items()]
    for lane in KEEP:
        out += [((at - 1) % STEPS + late, lane, level) for at, late, level in beat.get(lane, [])
                if (at - 1) // STEPS == now]
    return sorted(out)
