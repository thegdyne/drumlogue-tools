// The instrument's brain: a set of whole tracks in, one bar of hits at a time out. No sound, no page.
// Rule: every pattern comes from a bar that is in the set. It only chooses, it never makes one up.
const GROUPS = ["kick", "snare", "hats"];
const LANES = { kick: ["kick"], snare: ["snare", "layer", "rim"], hats: ["hat", "open hat"] };

// One beat of a set file, as { number, bpm, ladders, usual, fills }.
//   ladders[group]  its two-bar patterns, sparse to busy: { hits: [bar 1, bar 2], count, times }
//   usual[group]    the place in the ladder of the one the track plays most
//   fills           whole-kit bars that break the pattern: { hits: { kick, snare, hats }, onLine, far }
function readBeat(number, beat) {
  const total = beat.bars;
  if (!(total >= 1) || !(beat.bpm > 0) || !beat.clean) throw new Error(`Beat ${number} isn't one I can read`);
  const bars = Array.from({ length: total }, () => ({ kick: [], snare: [], hats: [] }));
  for (const group of GROUPS)
    for (const lane of LANES[group])
      for (const [at, late, level] of beat.clean[lane] ?? []) {
        const bar = Math.floor((at - 1) / 16);
        if (bar >= 0 && bar < total) bars[bar][group].push({ step: (at - 1) % 16, late, level, lane });
      }
  for (const bar of bars) for (const group of GROUPS) bar[group].sort((a, b) => a.step + a.late - b.step - b.late);

  const name = hits => hits.map(h => `${h.lane[0]}${h.lane.length}:${h.step}`).join(" ");
  const names = bars.map(bar => Object.fromEntries(GROUPS.map(g => [g, name(bar[g])])));
  const full = bars.findIndex(bar => bar.kick.length && bar.snare.length && bar.hats.length);
  const back = Math.max(0, full);

  // Fills: a bar unlike the ones two before and two after it, in a track that then goes on as it was.
  const steps = b => new Set(GROUPS.flatMap(g => bars[b][g].map(h => `${h.lane}:${h.step}`)));
  const apart = (a, b) => { const x = steps(a), y = steps(b); return [...x].filter(s => !y.has(s)).length + [...y].filter(s => !x.has(s)).length; };
  const whole = b => GROUPS.map(g => names[b][g]).join("/");
  const often = new Map();
  for (let b = 0; b < total; b++) often.set(whole(b), (often.get(whole(b)) ?? 0) + 1);
  // Which bar of eight its sections start on: where drums most often come in or leave.
  const starts = Array(8).fill(0);
  const playing = b => GROUPS.map(g => (bars[b][g].length ? 1 : 0)).join("");
  for (let b = 1; b < total; b++) if (playing(b) !== playing(b - 1)) starts[b % 8]++;
  const phrase = Math.max(...starts) > 0 ? starts.indexOf(Math.max(...starts)) : back % 8;
  const seen = new Set(), fills = [], isFill = new Set();
  for (let b = 2; b < total; b++) {
    const far = apart(b, b - 2);
    const onLine = (b - phrase + 8) % 8 === 7;
    const goesOn = b + 2 < total && apart(b - 2, b + 2) < far;
    const key = whole(b);
    if (far < 3 || often.get(key) > Math.max(2, total / 16) || GROUPS.every(g => !bars[b][g].length) || !(goesOn || onLine)) continue;
    isFill.add(b);
    if (seen.has(key)) continue;
    seen.add(key);
    fills.push({ hits: bars[b], onLine, far });
  }
  const ladders = {}, usual = {};
  for (const group of GROUPS) {
    const found = new Map();
    for (let b = back % 2; b + 1 < total; b += 2) {
      if (isFill.has(b) || isFill.has(b + 1)) continue;
      const pair = [bars[b][group], bars[b + 1][group]];
      if (!pair[0].length && !pair[1].length) continue;
      const key = `${names[b][group]}|${names[b + 1][group]}`;
      const entry = found.get(key) ?? { hits: pair, count: pair[0].length + pair[1].length, times: 0 };
      entry.times++;
      found.set(key, entry);
    }
    if (!found.size) {   // a track of one bar, or one with this drum in a single odd bar
      const b = bars.findIndex(bar => bar[group].length);
      if (b >= 0) found.set("only", { hits: [bars[b][group], bars[b][group]], count: 2 * bars[b][group].length, times: 1 });
    }
    // One that comes round again is a pattern. One heard once is more likely a fill or a slip.
    // Two bars with nothing in one of them is mostly a drum on its way in or out, and sounds like a fault going round. It
    // is kept only if it is what the track plays most.
    const all = [...found.values()], real = all.filter(p => p.times > 1);
    const common = real.reduce((best, p) => (p.times > (best?.times ?? 0) ? p : best), null);
    const steady = real.filter(p => p === common || (p.hits[0].length && p.hits[1].length));
    let ladder = (steady.length ? steady : all).sort((a, b) => a.count - b.count || b.times - a.times);
    const most = ladder.reduce((best, p) => (p.times > (best?.times ?? 0) ? p : best), null);
    if (ladder.length > 6) {   // the commonest six, still sparse to busy
      const kept = new Set([...ladder].sort((a, b) => b.times - a.times).slice(0, 6));
      ladder = ladder.filter(p => kept.has(p));
    }
    ladders[group] = ladder;
    usual[group] = Math.max(0, ladder.indexOf(most));
  }

  fills.sort((a, b) => b.onLine - a.onLine || b.far - a.far);
  return { number, bpm: beat.bpm, total, ladders, usual, fills: fills.slice(0, 4).sort((a, b) => a.far - b.far) };
}

function readSet(file) {
  if (!file || typeof file.beats !== "object") throw new Error("There are no beats in that file");
  const beats = Object.keys(file.beats).filter(n => Number(n) > 0).sort((a, b) => a - b).slice(0, 8).map(n => readBeat(Number(n), file.beats[n]));
  if (!beats.length) throw new Error("There are no beats in that file");
  const knobs = Object.values(file.sound?.knobs ?? {}).reduce((n, part) => n + Object.keys(part).length, 0) + (file.sound?.master === undefined ? 0 : 1);
  return { beats, kit: file.sound?.kit ?? null, knobs };
}

// Loud and soft: 0 makes every hit as loud as the loudest, 1 is the track's own, 2 doubles the difference.
function accented(level, top, amount) {
  return Math.max(8, Math.min(127, Math.round(top - (top - level) * amount)));
}

// What the player has asked for, and what is playing. Everything asked for lands on the next bar.
class Performer {
  constructor(set) {
    this.set = set;
    const at = Math.max(0, set.beats.findIndex(b => b.number === 9));
    this.rows = {};
    for (const group of GROUPS) this.rows[group] = { beat: at, busy: set.beats[at].usual[group], out: false, accents: 1 };
    this.fillAt = { 8: null, 16: null };
    const all = this.fills();
    const own = all.filter(f => f.beat === at);
    const from = own.length ? own : all;
    if (from.length) { this.fillAt[8] = from[0].id; this.fillAt[16] = from.at(-1).id; }
    this.start();
  }
  start() {
    this.bar = 0;             // the next bar to be made up
    this.fillNext = false;
    this.building = null;     // { from, to }, in bars
    this.buildAsked = false;
  }
  fills() {
    return this.set.beats.flatMap((beat, b) => beat.fills.map((fill, i) => ({ id: `${b}:${i}`, beat: b, name: `Beat ${beat.number}, fill ${i + 1}`, fill })));
  }
  // "own" is the kick's beat's: its smallest fill on 8, its biggest on 16.
  fill(id, place) {
    if (id !== "own") return this.fills().find(f => f.id === id) ?? null;
    const own = this.fills().filter(f => f.beat === this.rows.kick.beat);
    return (place === 8 ? own[0] : own.at(-1)) ?? null;
  }

  takeBeat(group, beat) {
    if (!this.set.beats[beat]?.ladders[group].length) return false;   // that track never has this drum
    Object.assign(this.rows[group], { beat, busy: this.set.beats[beat].usual[group] });
    return true;
  }
  build() {
    if (this.building || this.buildAsked) { this.building = null; this.buildAsked = false; }
    else this.buildAsked = true;
  }

  // Makes up the next bar: { number, place (1 to 16), rows, fill, building, hits: [{ at, lane, group, level }] }
  next() {
    const number = this.bar++;
    const place = number % 16 + 1;
    if (this.buildAsked) {
      // It climbs to a bar line after 8 or 16, for two bars at least.
      this.buildAsked = false;
      let to = number + 2;
      while (to % 8) to++;
      this.building = { from: number, to };
    }
    if (this.building && number >= this.building.to) {
      this.building = null;
      for (const group of GROUPS) this.rows[group].out = false;   // everything lands on the 1
    }
    const climb = this.building && { left: this.building.to - number, how: (number - this.building.from + 1) / (this.building.to - this.building.from) };

    let fill = null;
    if (this.fillNext) fill = this.fill(this.fillAt[8], 8) ?? this.fill(this.fillAt[16], 16);
    else if (place === 8 || place === 16) fill = this.fill(this.fillAt[place], place);
    if (climb && climb.left === 1) fill = this.fill(this.fillAt[16], 16) ?? fill;
    this.fillNext = false;

    const rows = {}, hits = [];
    for (const group of GROUPS) {
      const row = this.rows[group];
      const ladder = this.set.beats[row.beat].ladders[group];
      let busy = Math.min(row.busy, ladder.length - 1), out = row.out;
      if (climb) {
        if (group === "kick") out = true;
        if (group === "hats") out = false;   // the hats carry it
        if (group !== "kick") busy = Math.round(busy + (ladder.length - 1 - busy) * climb.how);
      }
      const from = fill ? fill.fill.hits[group] : ladder[busy]?.hits[number % 2] ?? [];
      const top = Math.max(0, ...from.map(h => h.level));
      const own = from.map(h => ({ at: h.step + h.late, step: h.step, lane: h.lane, group, level: accented(h.level, top, row.accents) }));
      rows[group] = { beat: row.beat, busy, out, hits: own };
      if (!out) hits.push(...own);
    }
    hits.sort((a, b) => a.at - b.at);
    return { number, place, rows, fill: fill?.name ?? null, building: climb ? climb.left : 0, hits };
  }
}

// Made-up tracks, in the same layout as a real set file, so the page treats them the same way.
// A digit is how loud (9 loudest), a dot is nothing. Each pattern is two bars.
function madeUp() {
  const tracks = {
    1: { bpm: 126, kick: ["9.........8.....|9.........8.....", "9......7..8.....|9.........8..7..", "9..7...7..8.....|9..7......8..7.."],
      snare: ["....9.......9...|....9.......9...", "....9.......9..3|....9..3....9..."],
      hat: ["..7...7...7...7.|..7...7...7...7.", "5.8.5.8.5.8.5.8.|5.8.5.8.5.8.5.8.", "638463846384638.|6384638463846384"], open: "",
      fills: ["9..7..8.8.8.....|....9..5.5.79.99|6.8.6.8.........", "9.........8.8.88|....9.......9.79|638463846384...."] },
    2: { bpm: 128, kick: ["9.......8.......|9.......8.......", "9......78.......|9......78.......", "9......78..6....|9......78..6..7."],
      snare: ["....9.......9...|....9.......9...", "....9.......9...|....9..4.4..9..."],
      hat: ["7...7...7...7...|7...7...7...7...", "7.5.7.5.7.5.7.5.|7.5.7.5.7.5.7.5.", "745375437453754.|7453754374537543"], open: "",
      fills: ["9......7........|....9.....779999|7.5.7.5.7......."] },
    7: { bpm: 124, kick: ["9.....8.........|9.....8...7.....", "9.....8...7.....|9..6..8...7.....", "9..6..8...7..6..|9..6..8.6.7..6.."],
      snare: ["....9.......9...|....9.......9...", "....9....3..9...|....9....3..9.4."],
      hat: ["..8...8...8...8.|..8...8...8...8.", "4.8.4.8.4.8.4.8.|4.8.4.8.4.834.8.", "4384438443844384|4384438443844384"], open: "",
      fills: ["9.....8.9.8.....|....9.......9797|4.8.4.8.4.8.....", "9...............|....9..79..79.99|................"] },
    9: { bpm: 128.6, kick: ["9.......8.......|9.........8.....", "9..7....8.......|9..7......8.....", "9..7....8..7..6.|9..7......8..7.."],
      snare: ["....9.......9...|....9.......9...", "....9.......9...|....9..3....9..4"], rim: "..........6.....|..6.......6.....",
      hat: ["8.5.8.5.8.5.8.5.|8.5.8.5.8.5.8.5.", "8646....8.4.8.86|8646.654.8468.46", "8646.6548.468.86|8646865484688486"], open: "................|..............7.",
      fills: ["9..7....8.7.....|....9.......9.89|8646....8.......", "9..7..7.........|....9..7..7.9999|8646............", "9...............|....7.7.8.8.9999|8.8.8.8........."] },
    11: { bpm: 130, kick: ["9..........8....|9..........8....", "9...7......8....|9.......7..8....", "9...7..6...8..6.|9...7...7..8..6."],
      snare: ["....9.......9...|....9.......9...", "....9.......9...|....9.....5.9..."],
      hat: ["8...8...8...8...|8...8...8...8...", "8.4684.68.4684.6|8.4684.68.4684.6", "8464846484648464|8464846484648466"], open: "......6.........|......6.......6.",
      fills: ["9...7......8.8.8|....9..5..5.9.7.|8.4684.68......."] },
    14: { bpm: 127, kick: ["9.....7.8.......|9.....7.8......."], snare: ["....9.......9...|....9.......9..."],
      hat: ["7.4.7.4.7.4.7.4.|7.4.7.4.7.4.7.4.", "7443744374437443|7443744374437446"], open: "", fills: [] },
  };
  const beats = {};
  for (const [number, t] of Object.entries(tracks)) {
    const clean = { kick: [], snare: [], hat: [], "open hat": [], rim: [], layer: [] };
    const put = (lane, bar, text) => [...(text ?? "")].forEach((c, s) => c !== "." && clean[lane].push([bar * 16 + s + 1, 0, Number(c) * 14]));
    const two = (lane, bar, text) => { const [a, b] = (text || "|").split("|"); put(lane, bar, a); put(lane, bar + 1, b); };
    const pick = (list, i) => list[Math.min(i, list.length - 1)];
    // Eight sections of eight bars. What each drum does in it: nothing (-1), or which of its patterns.
    const sections = [[1, -1, 0], [1, 0, 1], [0, 0, 1], [2, 1, 1], [-1, 0, 2], [1, 1, 2], [1, 0, 1], [0, 0, 0]];
    sections.forEach(([k, s, h], n) => {
      const fill = n > 0 && n < 7 && t.fills.length ? t.fills[(n - 1) % t.fills.length].split("|") : null;
      const often = n < 4 || n > 5;
      for (let i = 0; i < 8; i += 2) {
        const bar = n * 8 + i;
        const last = i === 6 && fill && often && n !== 0;
        const lay = (lane, text) => { const [a, b] = text.split("|"); put(lane, bar, a); if (!last) put(lane, bar + 1, b); };
        if (k >= 0) lay("kick", pick(t.kick, k));
        if (s >= 0) lay("snare", pick(t.snare, s));
        if (s >= 0 && t.rim) lay("rim", t.rim);
        lay("hat", pick(t.hat, h));
        if (h > 0 && t.open) lay("open hat", t.open);
        if (last) ["kick", "snare", "hat"].forEach((lane, j) => put(lane, bar + 1, fill[j]));
      }
    });
    beats[number] = { bpm: t.bpm, bars: 64, clean };
  }
  return { beats };
}
