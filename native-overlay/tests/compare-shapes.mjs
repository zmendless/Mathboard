// Runs the same sketches through shapes.js and the C port (tests/shapetest) and checks they agree.
import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
const here = new URL('.', import.meta.url).pathname;
const Shapes = new Function(readFileSync(`${here}../../shapes.js`, 'utf8') + '; return Shapes;')();

// Hand-drawn-looking strokes: a path through some points, sampled every few pixels, with a wobble.
function rng(seed) {
  return () => { seed |= 0; seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}
const r1 = (n) => Math.round(n * 10) / 10;
function sketch(corners, { step = 3, wobble = 1.5, seed = 1 } = {}) {
  const rand = rng(seed), out = [];
  let drift = 0;
  for (let i = 1; i < corners.length; i++) {
    const [a, b] = [corners[i - 1], corners[i]], len = Math.hypot(b[0] - a[0], b[1] - a[1]), n = Math.max(1, Math.ceil(len / step));
    for (let k = i === 1 ? 0 : 1; k <= n; k++) {
      drift = drift * 0.8 + (rand() - 0.5) * wobble;
      const t = k / n, nx = -(b[1] - a[1]) / (len || 1), ny = (b[0] - a[0]) / (len || 1);
      out.push({ x: r1(a[0] + (b[0] - a[0]) * t + nx * drift), y: r1(a[1] + (b[1] - a[1]) * t + ny * drift) });
    }
  }
  return out;
}
const around = (cx, cy, rx, ry, turns, rot = 0, start = 0, n = 90) => Array.from({ length: Math.round(n * turns) + 1 }, (_, i) => {
  const t = start + (i / n) * 2 * Math.PI, x = rx * Math.cos(t), y = ry * Math.sin(t);
  return [cx + x * Math.cos(rot) - y * Math.sin(rot), cy + x * Math.sin(rot) + y * Math.cos(rot)];
});
const rotated = (pts, deg, cx, cy) => pts.map(([x, y]) => {
  const a = (deg * Math.PI) / 180, dx = x - cx, dy = y - cy;
  return [cx + dx * Math.cos(a) - dy * Math.sin(a), cy + dx * Math.sin(a) + dy * Math.cos(a)];
});
const rest = (pts, n = 6) => [...pts, ...Array.from({ length: n }, (_, i) => ({ x: pts.at(-1).x + (i % 2), y: pts.at(-1).y }))];

const kinds = {
  line: [[100, 100], [400, 130]],
  steep: [[200, 100], [205, 400]],
  arrow: [[100, 300], [400, 300], [370, 280], [400, 300], [372, 322]],
  arrowUp: [[300, 500], [320, 200], [295, 230], [320, 200], [340, 232]],
  circle: around(300, 300, 120, 120, 1.12),
  ellipse: around(300, 300, 180, 90, 1.08, 0.5),
  flat: around(300, 300, 200, 70, 1.05, 0.05),
  square: [[100, 100], [300, 100], [300, 300], [100, 300], [100, 90]],
  tilted: rotated([[100, 100], [340, 100], [340, 260], [100, 260], [100, 110]], 20, 220, 180),
  triangle: [[100, 300], [250, 80], [400, 300], [95, 305]],
  pentagon: around(300, 300, 150, 150, 1.02, 0.3, 0, 5),
  hexagon: around(300, 300, 150, 150, 1.0, 0, 0, 6),
  house: [[100, 300], [100, 150], [200, 60], [300, 150], [300, 300], [95, 300]],
  kite: [[200, 60], [320, 200], [200, 420], [80, 200], [205, 55]],
  open3: [[100, 100], [300, 100], [300, 300], [100, 300], [100, 160]],
  zigzag: [[100, 100], [150, 200], [200, 100], [250, 200], [300, 100], [350, 200]],
  arc: around(300, 300, 150, 150, 0.45),
  hook: [[100, 100], [300, 100], [300, 150]],
  tiny: [[100, 100], [110, 104]],
  scribble: around(300, 300, 120, 60, 2.6, 0.2, 0, 23),
};
const cases = [];
for (const [name, corners] of Object.entries(kinds)) {
  for (const seed of [1, 2, 3]) for (const wobble of [0.5, 2.5]) cases.push({ name: `${name}/${seed}/${wobble}`, pts: sketch(corners, { seed, wobble }) });
  cases.push({ name: `${name}/rest`, pts: rest(sketch(corners, { seed: 9 })) });
}
cases.push({ name: 'one point', pts: [{ x: 5, y: 5 }] }, { name: 'two points', pts: [{ x: 5, y: 5 }, { x: 400, y: 5 }] });

let input = '';
const expected = [];
for (const c of cases) {
  input += `recognize ${c.pts.length}\n${c.pts.map((p) => `${p.x} ${p.y}`).join('\n')}\n`;
  expected.push({ name: c.name, shape: Shapes.recognize(c.pts) });
}
for (const [name, square, a, b] of [['line', 1, [10, 10], [300, 14]], ['line', 0, [10, 10], [300, 14]], ['arrow', 1, [400, 400], [380, 100]],
  ['arrow', 0, [400, 400], [380, 100]], ['arrow', 1, [5, 5], [5.5, 5.2]], ['line', 1, [0, 0], [100, 100]]]) {
  input += `segment ${name} ${square} ${a.join(' ')} ${b.join(' ')}\n`;
  expected.push({ name: `segment ${name} ${square}`, shape: Shapes.segment(name, { x: a[0], y: a[1] }, { x: b[0], y: b[1] }, !!square) });
}

const out = execFileSync(`${here}shapetest`, { input, maxBuffer: 1 << 26 }).toString().split('\n');
let line = 0, worst = 0, failures = 0;
const seen = {};
for (const e of expected) {
  const head = out[line++].split(' ');
  const js = e.shape ? e.shape.name : 'none';
  seen[js] = (seen[js] || 0) + 1;
  if (head[0] !== js) { console.log(`FAIL ${e.name}: ${js} in JS, ${head[0]} in C`); failures++; }
  if (head[0] === 'none') continue;
  const paths = Array.from({ length: +head[1] }, () => {
    const [closed, n] = out[line++].split(' ').map(Number);
    return { closed, pts: Array.from({ length: n }, () => out[line++].split(' ').map(Number)) };
  });
  if (!e.shape || paths.length !== e.shape.paths.length) { if (e.shape) { console.log(`FAIL ${e.name}: ${e.shape.paths.length} paths vs ${paths.length}`); failures++; } continue; }
  paths.forEach((p, k) => {
    const q = e.shape.paths[k];
    if (q.closed !== !!p.closed || q.pts.length !== p.pts.length) { console.log(`FAIL ${e.name}: path ${k} differs`); failures++; return; }
    q.pts.forEach((pt, i) => {
      const d = Math.max(Math.abs(pt.x - p.pts[i][0]), Math.abs(pt.y - p.pts[i][1]));
      worst = Math.max(worst, d);
      if (d > 1e-6) { console.log(`FAIL ${e.name}: point ${i} of path ${k} differs by ${d}`); failures++; }
    });
  });
}
console.log(`${expected.length} sketches compared (${Object.entries(seen).map(([k, v]) => `${v} ${k}`).join(', ')}), largest difference ${worst.toExponential(2)}, ${failures} failures`);
process.exit(failures ? 1 : 0);
