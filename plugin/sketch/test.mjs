import { readFileSync } from "node:fs";
import assert from "node:assert";
const src = readFileSync(new URL("engine.js", import.meta.url), "utf8");
const { readSet, Performer, madeUp, GROUPS, LANES } = new Function(src + ";return {readSet,Performer,madeUp,GROUPS,LANES}")();
const files = [["made up", madeUp()]];
if (process.argv[2]) files.push(["file", JSON.parse(readFileSync(process.argv[2], "utf8"))]);
for (const [what, file] of files) {
  const set = readSet(file);
  for (const b of set.beats) console.log(what, b.number, GROUPS.map(g => `${g} ${b.ladders[g].map(p => p.count).join("<")} usual ${b.usual[g] + 1}`).join(" | "), "| fills", b.fills.length, b.fills.map(f => f.onLine));
  // every bar of every group is one that is in the file
  const real = new Set();
  for (const b of set.beats) for (const g of GROUPS) for (let bar = 0; bar < b.total; bar++)
    real.add(g + LANES[g].flatMap(l => (file.beats[b.number].clean[l] ?? []).filter(h => Math.floor((h[0] - 1) / 16) === bar).map(h => `${l}${(h[0] - 1) % 16 + h[1]}`)).sort().join());
  const p = new Performer(set); let r = 7; const rnd = n => (r = (r * 48271) % 2147483647) % n;
  let fills = 0, builds = 0, landed = 0, was = 0;
  for (let i = 0; i < 6000; i++) {
    const g = GROUPS[rnd(3)];
    if (!rnd(4)) p.takeBeat(g, rnd(set.beats.length));
    if (!rnd(4)) p.rows[g].busy = rnd(set.beats[p.rows[g].beat].ladders[g].length);
    if (!rnd(6)) p.rows[g].out = !p.rows[g].out;
    let off = false; if (!rnd(20)) { off = !!p.building; p.build(); builds++; }
    if (!rnd(9)) p.fillNext = true;
    const asked = JSON.stringify(p.rows), bar = p.next();
    if (bar.fill) fills++;
    if (was === 1 && !off) { assert(GROUPS.every(g => !bar.rows[g].out)); assert.equal(bar.number % 8, 0); landed++; }
    was = bar.building;
    for (const g of GROUPS) {
      assert(real.has(g + bar.rows[g].hits.map(h => `${h.lane}${h.at}`).sort().join()), "not in the file");
      if (bar.rows[g].out) assert(!bar.hits.some(h => h.group === g));
      if (!bar.building && was === 0 && !bar.fill) assert.equal(bar.rows[g].beat, JSON.parse(asked)[g].beat);
    }
    for (const h of bar.hits) assert(h.level >= 1 && h.level <= 127);
  }
  console.log(what, "ok: 6000 bars, all from the file;", fills, "fills,", landed, "builds landed on the 1");
}
{ // as recorded, accents at 1 change nothing
  const f = madeUp(), p = new Performer(readSet(f)); p.fillAt = { 8: null, 16: null };
  const b = p.next(); const levels = new Set(f.beats[9].clean.hat.map(h => h[2])); assert(b.rows.hats.hits.filter(h => h.lane === "hat").every(h => levels.has(h.level)));
  p.rows.hats.accents = 0; assert.equal(new Set(p.next().rows.hats.hits.map(h => h.level)).size, 1);
}
