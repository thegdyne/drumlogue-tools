// The plugin against the page it is made from, hit for hit, for the whole set. Nothing is sent anywhere.
//   node tools/seed/parity.mjs <set file> <the Tests program>
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const page = readFileSync(new URL("../../source/capsules/seed-player/sketch/seed-player-sketch-v17.html", import.meta.url), "utf8");
const scripts = [...page.matchAll(/<script>([\s\S]*?)<\/script>/g)].map(m => m[1]);
const cut = (from, to) => { const s = scripts[3], i = s.indexOf(from), j = s.indexOf(to, i); if (i < 0 || j < 0) throw new Error(`the page has no ${from}`); return s.slice(i, j); };
const data = JSON.parse(readFileSync(resolve(process.argv[2]), "utf8"));
const brain = [scripts[0], scripts[1], cut("const TOP = 118", "const strikes ="), cut("const CHANGES =", "// What has to be sent to make")].join("\n").replace(/const SET = .*/, was => data.set ? `const SET = ${JSON.stringify(data.set.map(s => s[0]))};` : was);
const { SeedPlayer, GROUPS, velocityFor, wearing, TOP, IN_PLACE } = new Function(`${brain}; return { SeedPlayer, GROUPS, velocityFor, wearing, TOP, IN_PLACE };`)();
const [file, tests] = process.argv.slice(2).map(p => resolve(p));
const p = new SeedPlayer(data);
const NOTE = { BD: 36, SD: 38, LT: 43, HC: 39, CH: 42, OH: 46 }, expected = [];
p.choose(0); p.past = [];
for (let n = 0, bar; (bar = p.take()); n++) {
  const beat = bar.state.pick, plan = wearing(data.beats[p.set.beats[beat].number].tr6s);
  for (const g of GROUPS) for (const h of bar.rows[g].hits) for (const [part, under] of plan.plays[h.lane] ?? plan.plays[IN_PLACE[h.lane]] ?? []) {
    const at = bar.track === 0 ? Math.max(0, h.at) : h.at;
    expected.push([(n * 16 + at) * 6000, NOTE[part], velocityFor(plan.loud[part] ?? [-40, -32, -28], 40 * Math.log10(p.loud(h, bar.rows[g].top) / TOP) + under)]);
  }
  if (p.coming) p.handOver();
}
const out = join(mkdtempSync(join(tmpdir(), "seed-")), "sent");
execFileSync(tests, ["[.seed-file]"], { stdio: "ignore", env: { ...process.env, SEED_PLAYER_BEATS: file, SEED_PLAYER_OUT: out } });
const sent = readFileSync(out, "utf8").trim().split("\n").map(l => l.split(" ").map(Number));
const waiting = new Map();
for (const [at, status, note, v] of sent) if (status === 0x99) { const k = `${note} ${v}`; waiting.set(k, [...(waiting.get(k) ?? []), at]); }
const wrong = [];
for (const [at, note, v] of expected) { const near = waiting.get(`${note} ${v}`) ?? [], i = near.findIndex(x => Math.abs(x - at) <= 2); if (i < 0) wrong.push(`missing: bar ${Math.floor(at / 96000) + 1}, note ${note} at ${v}`); else near.splice(i, 1); }
for (const [k, near] of waiting) for (const at of near) wrong.push(`extra: bar ${Math.floor(at / 96000) + 1}, note ${k}`);
console.log(`${expected.length} hits, kits ${sent.filter(s => s[1] === 0xc9 && s[0] > 0).map(s => s[2] + 1).join(", ")} after the first`);
console.log(wrong.length ? `NOT THE SAME: ${wrong.length}\n${wrong.slice(0, 12).join("\n")}` : "THE SAME, hit for hit");
process.exit(wrong.length ? 1 : 0);
