// The plugin against the page it is made from, hit for hit: the whole set, and then long runs of random pressing. Nothing is sent anywhere.
//   node tools/seed/parity.mjs <set file> <the Tests program> [how many random runs]
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const [file, tests] = process.argv.slice(2, 4).map(p => resolve(p)), runs = Number(process.argv[4] ?? 20);
const data = JSON.parse(readFileSync(file, "utf8"));
const page = readFileSync(new URL("../../source/capsules/seed-player/sketch/seed-player-sketch-v17.html", import.meta.url), "utf8");
const scripts = [...page.matchAll(/<script>([\s\S]*?)<\/script>/g)].map(m => m[1]);
const cut = (from, to) => { const s = scripts[3], i = s.indexOf(from), j = s.indexOf(to, i); if (i < 0 || j < 0) throw new Error(`the page has no ${from}`); return s.slice(i, j); };
// Everything of the page but its window, with a clock of ours: its player, its time, and its buttons
// One thing is put right in it first: where a track has no bars without a kick, its breakdown had Energy put on it twice, the first time for good
const once = s => { const from = "hats: this.barOf(this.now, this.here + i).rows.hats.hits"; if (!s.includes(from)) throw new Error("the page's breakdown has changed"); return s.replace(from, "hats: this.plainly(() => this.barOf(this.now, this.here + i).rows.hats.hits)").replace("  land(end) {", "  plainly(make) { const was = this.energy; this.energy = 0.5; try { return make(); } finally { this.energy = was; } }\n  land(end) {"); };
const code = [scripts[0], once(scripts[1]).replace(/const SET = .*/, was => data.set ? `const SET = ${JSON.stringify(data.set.map(s => s[0]))};` : was),
  cut("const TOP = 118", "const strikes ="), cut("const CHANGES =", "// What has to be sent to make"), cut("// ---- Time.", "// ---- The window"), cut("const hushed =", "const strength =")].join("\n");

function runPage(presses, steps) {
  let time = 0, dressed = { beat: 0, at: 0 };
  const hits = [], whose = new WeakMap(), drum = { on: true };
  const NOTE = { BD: 36, SD: 38, LT: 43, HC: 39, CH: 42, OH: 46 };
  const api = new Function("clock", "drum", "strikeDrum", "redress", "data", "setInterval", "clearInterval", "Worker", "whose", `
    const heardLate = () => 0, draw = () => {}, quiet = () => {}, note = () => {}, wake = () => {}, strike = () => {}, decayOf = () => 0;
    let bpm = 120, peek = null;
    ${code}
    const player = new SeedPlayer(data); player.choose(0); player.arrive(0); player.past = []; player.roll = 2; player.lengths = {};
    return { player, GROUPS, velocityFor, wearing, TOP, IN_PLACE, barsNow: () => [now, ...planned].filter(Boolean),
      begin() { player.start(); barAt = 0; playing = true; }, tick, change, rollNow, breakNow, relast, playing: () => playing, next: () => barAt };
  `)(() => time, drum, hit => api.hit(hit), at => { const b = api.player.now.pick; if (b !== dressed.beat) dressed = { beat: b, at }; }, data, () => 0, () => {}, null, whose);
  const plans = data.set ? data.set.map(s => wearingOf(s[0])) : api.player.set.beats.map(b => wearingOf(b.number));
  function wearingOf(n) { return api.wearing(data.beats[n].tr6s); }
  // The page strikes what it has worked out up to now. What the hit is, and when, is caught here
  let ahead = null;
  const p = api.player;
  const loud = p.loud.bind(p);
  p.loud = (hit, top) => { ahead = { hit, top }; return loud(hit, top); };
  api.hit = struck => {
    const { hit } = ahead, tag = whose.get(hit);
    const beat = tag.beat, plan = plans[beat], top = beat === p.now.pick ? ahead.top : tag.top;
    let at = tag.line + hit.at * 0.125;
    if (tag.first) at = Math.max(tag.line, at);
    if (beat === dressed.beat && tag.pressed) at = Math.max(at, dressed.at);
    const dB = 40 * Math.log10(loud(hit, top) / api.TOP);
    for (const [part, under] of plan.plays[hit.lane] ?? plan.plays[api.IN_PLACE[hit.lane]] ?? []) hits.push([at * 48000, NOTE[part], api.velocityFor(plan.loud[part] ?? [-40, -32, -28], dB + under)]);
  };
  const tag = pressed => { for (const e of api.barsNow()) for (const g of api.GROUPS) for (const hit of e.bar.rows[g].hits) if (!whose.has(hit)) whose.set(hit, { beat: e.bar.rows[g].beat ?? e.bar.state.pick, top: e.bar.rows[g].top, line: e.at, first: e.bar.track === 0, pressed }); };
  // The page makes a bar and can strike from it in the same tick, so bars are tagged as they are made
  const barAt = p.barAt.bind(p); let pressing = false;
  p.barAt = (n, hand) => { const bar = barAt(n, hand); for (const g of api.GROUPS) for (const hit of bar.rows[g].hits) whose.set(hit, { beat: bar.rows[g].beat ?? bar.state.pick, top: bar.rows[g].top, line: n * 2, first: bar.track === 0, pressed: pressing }); return bar; };
  const DO = {
    beat: v => { p.choose(v); api.change(4); },
    roll: api.rollNow, breakdown: api.breakNow,
    loop: v => { p.follow(!v); api.change(4); },
    energy: v => { p.energy = v; api.change(); }, accents: v => { p.accents = v; }, size: v => { p.roll = v; api.change(); },
    rest: v => { if (p.rest === v) return; p.rest = v; if (p.resting()) api.relast(); api.change(); },
    out: (v, lane) => { const l = ["kick", "snare", "hats", "snare 2", "rim", "open hat"][lane]; if (lane < 3) p.out[l] = !!v; else p.mute[l] = !!v; },
  };
  const made = [];
  api.begin();
  const queue = [...presses];
  for (let block = 0; block * 128 < steps * 6000 && api.playing() && !p.over; block++) {
    time = block * 128 / 48000;
    while (queue.length && (queue[0].step + 0.1) * 6000 <= block * 128) {
      const { step, what, value } = queue.shift();
      if (p.coming && step % 16 > 13) continue;   // the page hands over early for an early hit. Too close to call
      made.push([step, what, value]);
      pressing = true;
      if (what.startsWith("out")) DO.out(value, Number(what[3])); else DO[what](value);
      pressing = false;
    }
    api.tick();
  }
  const over = p.over;
  for (let i = 0; i < 400 && over && api.playing(); i++) { time += 128 / 48000; api.tick(); }
  return { hits, made, end: over ? Infinity : time * 48000 - 30000 };
}

const folder = mkdtempSync(join(tmpdir(), "seed-"));
function runPlugin(made, steps) {
  const out = join(folder, "sent"), asks = join(folder, "presses");
  writeFileSync(asks, [...made, [steps, "end", 0]].map(m => m.join(" ")).join("\n"));
  execFileSync(tests, ["[.seed-file]"], { stdio: "ignore", env: { ...process.env, SEED_PLAYER_BEATS: file, SEED_PLAYER_OUT: out, SEED_PLAYER_PRESSES: asks } });
  return readFileSync(out, "utf8").trim().split("\n").map(l => l.split(" ").map(Number));
}
function compare({ hits, made, end }, sent) {
  const waiting = new Map(), wrong = [];
  for (const [at, status, note, v] of sent) if (status === 0x99 && at >= 0) { const k = `${note} ${v}`; waiting.set(k, [...(waiting.get(k) ?? []), at]); }
  const where = at => `bar ${Math.floor(at / 96000) + 1}, step ${(at / 6000 % 16 + 1).toFixed(2)}`;
  let n = 0;
  for (const [at, note, v] of hits) {
    if (at >= end) continue;
    n++;
    const near = waiting.get(`${note} ${v}`) ?? [], i = near.findIndex(x => Math.abs(x - at) <= 2);
    if (i < 0) wrong.push([at, `missing: ${where(at)}, note ${note} at ${v}`]); else near.splice(i, 1);
  }
  for (const [k, near] of waiting) for (const at of near) if (at < end) wrong.push([at, `extra: ${where(at)}, note ${k}`]);
  // Set aside, and counted: the page settles a hit 45 ms before it sounds, where the plugin still listens to a press. And until a press of
  // a beat, loop or breakdown takes over, on the next quarter note, the page judges the last hits before it by what comes after it.
  const close = at => made.some(([step, what]) => { const from = (step + 0.1) * 6000; return at >= from - 130 && at < (["beat", "loop", "breakdown"].includes(what) ? (Math.ceil((from + 2160) / 24000) * 24000 + 60) : from + 2300); });
  const real = wrong.filter(w => !close(w[0]));
  aside += wrong.length - real.length;
  return { n, wrong: real.sort((a, b) => a[0] - b[0]).map(w => w[1]), made };
}

const bars = (data.set?.map(s => s[0]) ?? Object.keys(data.beats)).reduce((n, b) => n + data.beats[b].bars, 0);
let total = 0, bad = 0, aside = 0;
const report = (name, steps, presses) => {
  const mine = runPage(presses, steps), { n, wrong, made } = compare(mine, runPlugin(mine.made, steps));
  total += n;
  if (!wrong.length) return;
  bad++;
  if (bad < 4) console.log(`${name}: ${wrong.length} of ${n} NOT THE SAME\n  ${wrong.slice(0, 8).join("\n  ")}\n  pressed: ${made.slice(0, 14).map(([s, w, v]) => `bar ${(s >> 4) + 1} step ${s % 16 + 1} ${w} ${v}`).join("; ")}`);
};
report("The whole set", (bars + 2) * 16, []);
if (!bad) console.log(`The whole set: ${total} hits, THE SAME`);
for (let run = 0; run < runs; run++) {
  let seed = 20270101 + run * 977;
  const roll = n => (seed = (seed * 48271) % 2147483647) % n;
  const presses = [], steps = 16 * 400, only = ["beat", "roll", "breakdown", "loop", "energy", "accents", "size", "rest", "out"];
  const kinds = run < only.length ? [only[run]] : [...only, "beat", "roll", "breakdown", "breakdown", "loop", "out"];
  let loop = 0;
  for (let step = 3 + roll(20); step < steps - 64; step += 1 + roll(run % 2 ? 40 : 110)) {
    const what = kinds[roll(kinds.length)], count = Object.keys(data.beats).length;
    const value = { beat: () => roll(count), roll: () => 1, breakdown: () => 1, loop: () => (loop = 1 - loop), energy: () => roll(21) / 20, accents: () => roll(11) / 10, size: () => roll(5), rest: () => [4, 8, 16, 32][roll(4)], out: () => roll(2) }[what]();
    presses.push({ step, what: what === "out" ? `out${roll(6)}` : what, value });
  }
  report(`Run ${run + 1}, ${kinds.length > 1 ? "everything" : kinds[0]}`, steps, presses);
}
if (runs) console.log(`${runs} runs of random pressing, ${total} hits in all: ${bad ? `${bad} NOT THE SAME` : "THE SAME, hit for hit"}. Set aside, too close to a press to call: ${aside}`);
process.exit(bad ? 1 : 0);
