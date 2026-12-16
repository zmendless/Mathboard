// Runs the same strokes through ink.js and the C port (tests/inktest) and checks they agree.
import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
const here = new URL('.', import.meta.url).pathname;
const arcs = [];
globalThis.Path2D = class { moveTo() {} lineTo() {} closePath() {} addPath() {} arc(x, y, r) { arcs.push([x, y, r]); } };
const Ink = new Function(readFileSync(`${here}../../ink.js`, 'utf8') + '; return Ink;')();

const pens = {
  marker: { size: 12, stabilizer: 30, smoothing: 8, cornerAngle: 180, thinning: 0, taperStart: 40, taperEnd: 40 },
  nib: { size: 12, stabilizer: 14, smoothing: 4, cornerAngle: 80, thinning: 0, taperStart: 3, taperEnd: 6, nibAngle: 40 },
  highlighter: { size: 22, stabilizer: 10, smoothing: 6, cornerAngle: 180, thinning: 0, taperStart: 0, taperEnd: 0, nibAngle: 75, nibEdge: 0.16 },
  brush: { size: 14, stabilizer: 20, smoothing: 6, cornerAngle: 120, thinning: 0.65, taperStart: 30, taperEnd: 50 },
};
const r1 = (n) => Math.round(n * 10) / 10;
const strokes = {
  sine: Array.from({ length: 300 }, (_, i) => ({ x: 100 + i * 3, y: 300 + Math.sin(i / 15) * 80, v: 0.5 + 0.4 * Math.sin(i / 7) })),
  corners: [...Array.from({ length: 80 }, (_, i) => ({ x: 100 + i * 4, y: 100, v: 1 })), ...Array.from({ length: 80 }, (_, i) => ({ x: 420, y: 100 + i * 4, v: 1.5 })),
    ...Array.from({ length: 80 }, (_, i) => ({ x: 420 - i * 4, y: 420 - i * 2, v: 0.3 }))],
  spiral: Array.from({ length: 400 }, (_, i) => ({ x: 500 + Math.cos(i / 20) * i * 0.6, y: 500 + Math.sin(i / 20) * i * 0.6, v: (i % 50) / 25 })),
  dot: [{ x: 50, y: 50, v: 0 }],
  short: [{ x: 50, y: 50, v: 0 }, { x: 52, y: 51, v: 0.2 }, { x: 55, y: 53, v: 0.4 }],
};
for (const s of Object.values(strokes)) for (const p of s) { p.x = r1(p.x); p.y = r1(p.y); p.v = Math.round(p.v * 1000) / 1000; }

let input = '', expected = [];
for (const [pn, pen] of Object.entries(pens)) for (const [sn, raw] of Object.entries(strokes)) {
  input += `look ${pen.size} ${pen.stabilizer} ${pen.smoothing} ${pen.cornerAngle} ${pen.thinning} ${pen.taperStart} ${pen.taperEnd} ${pen.nibAngle !== undefined ? 1 : 0} ${pen.nibAngle ?? 0} ${pen.nibEdge ?? 0}\n${raw.length}\n`;
  input += raw.map((p) => `${p.x} ${p.y} ${p.v}`).join('\n') + '\n';
  const f = new Ink.Fitter(pen), checkpoints = [];
  raw.forEach((p, i) => { f.add(p); if (i % 25 === 24) { const cur = f.current(); checkpoints.push({ cur, frozen: f.out.length, settled: Ink.settledCount(cur, f.out.length, pen) }); } });
  const final = f.finish();
  arcs.length = 0;
  if (pen.nibAngle === undefined && final.length >= 2) Ink.outline(final, pen.size, pen, 0, final.length);
  expected.push({ name: `${pn}/${sn}`, checkpoints, final, kept: pen.nibAngle === undefined && final.length >= 2 ? arcs.map((a) => a[2]) : null });
}

const out = execFileSync(`${here}inktest`, { input, maxBuffer: 1 << 28 }).toString().split('\n');
let line = 0, worst = 0, failures = 0;
const readPts = (tag) => {
  const [t, n] = out[line++].split(' ');
  if (t !== tag) throw new Error(`expected ${tag}, got ${t} at line ${line}`);
  return Array.from({ length: +n }, () => out[line++].split(' ').map(Number));
};
const comparePts = (name, js, c) => {
  if (js.length !== c.length) { console.log(`FAIL ${name}: ${js.length} points in JS, ${c.length} in C`); failures++; return; }
  for (let i = 0; i < js.length; i++) {
    const d = Math.max(Math.abs(js[i].x - c[i][0]), Math.abs(js[i].y - c[i][1]), Math.abs(js[i].v - c[i][2]));
    worst = Math.max(worst, d);
    if (d > 1e-6) { console.log(`FAIL ${name}: point ${i} differs by ${d}`); failures++; return; }
  }
};
for (const e of expected) {
  e.checkpoints.forEach((cp, k) => {
    comparePts(`${e.name} current#${k}`, cp.cur, readPts('current'));
    const [, frozen, , settled] = out[line++].split(' ').map(Number);
    if (frozen !== cp.frozen || settled !== cp.settled) { console.log(`FAIL ${e.name} #${k}: frozen/settled ${cp.frozen}/${cp.settled} vs ${frozen}/${settled}`); failures++; }
  });
  comparePts(`${e.name} final`, e.final, readPts('final'));
  const k = +out[line++].split(' ')[1], kept = Array.from({ length: k }, () => out[line++].split(' ').map(Number));
  if (e.kept) {
    if (e.kept.length !== k) { console.log(`FAIL ${e.name}: kept ${e.kept.length} vs ${k}`); failures++; }
    else e.kept.forEach((r, i) => { const d = Math.abs(r - kept[i][1]); worst = Math.max(worst, d); if (d > 1e-6) { console.log(`FAIL ${e.name}: radius ${i} differs by ${d}`); failures++; } });
  }
}
console.log(`${expected.length} strokes compared, largest difference ${worst.toExponential(2)}, ${failures} failures`);
process.exit(failures ? 1 : 0);
