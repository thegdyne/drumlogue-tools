// The plugin against the sketch it was made from, hit for hit, over a long run of random pressing. Nothing is sent anywhere.
//   node tools/drums/parity.mjs <set file> <the Tests program>
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const engine = readFileSync(new URL("../../source/capsules/drum-player/sketch/engine.js", import.meta.url), "utf8");
const { readSet, Performer, GROUPS } = new Function(`${engine}; return { readSet, Performer, GROUPS };`)();
const [file, tests] = process.argv.slice(2).map(p => resolve(p));
const set = readSet(JSON.parse(readFileSync(file, "utf8")));
const p = new Performer(set), list = p.fills().slice(0, 22);
let seed = 20261231;
const roll = n => (seed = (seed * 48271) % 2147483647) % n;
const asks = [], expected = [];
const ask = { rows: GROUPS.map(() => ({ beat: 0, busy: 0, out: 0, accents: 50 })), fills: [1, 1] };
const fillOf = n => (n === 0 ? null : n === 1 ? "own" : list[n - 2]?.id ?? null);
for (let bar = 0; bar < 1500; bar++) {
  ask.rows.forEach((row, g) => {
    if (!roll(4)) { const b = roll(set.beats.length); if (set.beats[b].ladders[GROUPS[g]].length) row.beat = b; }
    if (!roll(4)) row.busy = roll(7);
    if (!roll(5)) row.out = 1 - row.out;
    if (!roll(6)) row.accents = roll(101);
  });
  if (!roll(10)) ask.fills[roll(2)] = roll(24);
  const fill = !roll(9), build = !roll(14);
  asks.push([...ask.rows.flatMap(r => [r.beat, r.busy, r.out, r.accents]), ...ask.fills, +fill, +build].join());
  GROUPS.forEach((g, i) => {
    const { beat, busy, out, accents } = ask.rows[i], ladder = set.beats[beat].ladders[g];
    p.rows[g] = { beat, busy: busy ? Math.min(busy - 1, ladder.length - 1) : set.beats[beat].usual[g], out: !!out, accents: accents / 50 };
  });
  p.fillAt = { 8: fillOf(ask.fills[0]), 16: fillOf(ask.fills[1]) };
  if (fill) p.fillNext = true;
  if (build) p.build();
  for (const h of p.next().hits) expected.push([(bar * 16 + h.at) * 6000, h.lane, h.level]);   // at 120
}
const out = join(mkdtempSync(join(tmpdir(), "drums-")), "sent");
execFileSync(tests, ["[.drums-file]"], { stdio: "ignore", env: { ...process.env, DRUM_PLAYER_BEATS: file, DRUM_PLAYER_ASKS: asks.join(" "), DRUM_PLAYER_OUT: out } });
const lanes = { 0: "kick", 1: "snare", 2: "layer", 4: "hat", 5: "open hat", 6: "rim" };
const sent = readFileSync(out, "utf8").split("\n").filter(l => l.startsWith("sent")).map(l => l.split(" ").slice(1).map(Number))
  .filter(([at, status]) => at >= 0 && status >> 4 === 9).map(([at, status, , level]) => [at, lanes[status & 15], level]);
const waiting = new Map();
for (const [at, lane, level] of sent) { const k = `${lane} ${level}`; waiting.set(k, [...(waiting.get(k) ?? []), at]); }
const end = asks.length * 96000 - 1, wrong = [];
for (const [at, lane, level] of expected) {
  if (at >= end) continue;
  const near = waiting.get(`${lane} ${level}`) ?? [], i = near.findIndex(x => Math.abs(x - Math.max(0, at)) <= 2);
  if (i < 0) wrong.push(`missing: bar ${Math.floor(at / 96000) + 1}, ${lane} ${level}`); else near.splice(i, 1);
}
for (const [k, near] of waiting) for (const at of near) if (at < end - 12000) wrong.push(`extra: bar ${Math.floor(at / 96000) + 1}, ${k}`);
console.log(`${expected.length} hits over ${asks.length} bars`);
console.log(wrong.length ? `NOT THE SAME: ${wrong.length}\n${wrong.slice(0, 12).join("\n")}` : "THE SAME, hit for hit");
process.exit(wrong.length ? 1 : 0);
