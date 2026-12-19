import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
globalThis.nerdamer = require('nerdamer/all.min.js');
const Algebra = require('../algebra.js');
const N = globalThis.nerdamer;

const verbose = process.argv.includes('-v');
const only = process.argv.find((a) => a.startsWith('--only='))?.slice(7);

const PTS = [0.7, 1.3, 2.1, -0.4, 3.7];
function evalAt(expr, vars) {
  const v = N(expr, Object.fromEntries(Object.entries(vars).map(([k, x]) => [k, String(x)]))).evaluate().text('decimals');
  return Number(v);
}
function same(a, b, tol = 1e-6) {
  const names = [...new Set([...N(a).variables(), ...N(b).variables()])].filter((v) => !['pi', 'e'].includes(v));
  for (let k = 0; k < PTS.length; k++) {
    const vars = Object.fromEntries(names.map((n, j) => [n, PTS[(k + j) % PTS.length]]));
    const x = evalAt(a, vars), y = evalAt(b, vars);
    if (!Number.isFinite(x) && !Number.isFinite(y)) continue;
    if (!(Math.abs(x - y) <= tol * Math.max(1, Math.abs(x), Math.abs(y)))) return false;
  }
  return true;
}
function exactPart(tex) {
  const t = tex.replace(/^=\s*/, '').split(/\\approx|(?<!\\le|\\ge)=/)[0].replace(/\+\s*C\s*$/, '').trim();
  return Algebra.toAlgebra(t);
}
function decimalPart(tex) {
  const m = /\\approx\s*(-?[\d.]+)/.exec(tex);
  return m ? Number(m[1]) : null;
}
function solutions(tex) {
  return tex.split(/,\\quad|,\s*\\quad/).map((part) => {
    const m = /^\s*([A-Za-z]\w*)\s*(=|\\approx)\s*(.*)$/.exec(part.trim());
    if (!m) return null;
    const value = m[3].replace(/\s*\+\s*2?k\\pi\s*$/, '');
    return { name: m[1], expr: m[2] === '=' ? exactPart(value) : value.trim(), approx: m[2] !== '=' };
  });
}

const CASES = [
  ['2 + 3 =', { answer: '5' }],
  ['12 \\times 7 =', { answer: '84' }],
  ['12 \\cdot 7 + 3 =', { answer: '87' }],
  ['100 - 37 =', { answer: '63' }],
  ['144 \\div 12 =', { answer: '12' }],
  ['2^{10} =', { answer: '1024' }],
  ['\\frac{1}{2} + \\frac{1}{3} =', { answer: '5/6' }],
  ['\\frac{3}{4} \\cdot \\frac{2}{9} =', { answer: '1/6' }],
  ['\\frac{2}{3} \\div \\frac{4}{5} =', { answer: '5/6' }],
  ['0.25 + 0.5 =', { answer: '3/4' }],
  ['-3 - 5 =', { answer: '-8' }],
  ['(2 + 3)(4 - 1) =', { answer: '15' }],
  ['2(3 + 4) =', { answer: '14' }],
  ['3^2 + 4^2 =', { answer: '25' }],
  ['5! =', { answer: '120' }],
  ['\\left| -7 \\right| =', { answer: '7' }],
  ['|3 - 10| =', { answer: '7' }],
  ['\\frac{7}{8} =', { answer: '7/8' }],
  ['1.5 \\times 4 =', { answer: '6' }],
  ['10 \\% \\text{ of } 50 =', { answer: '5' }],
  ['20\\% \\cdot 80 =', { answer: '16' }],
  ['2 \\times 10^{3} =', { answer: '2000' }],
  ['3.2 \\times 10^{-2} =', { answer: '0.032' }],
  ['\\sqrt{144} =', { answer: '12' }],
  ['\\sqrt{2} =', { answer: 'sqrt(2)' }],
  ['\\sqrt{8} =', { answer: '2*sqrt(2)' }],
  ['\\sqrt[3]{27} =', { answer: '3' }],
  ['8^{\\frac{2}{3}} =', { answer: '4' }],
  ['2^{-3} =', { answer: '1/8' }],
  ['\\sqrt{50} + \\sqrt{18} =', { answer: '8*sqrt(2)' }],
  ['(\\sqrt{3})^2 =', { answer: '3' }],
  ['\\frac{1}{\\sqrt{2}} =', { answer: 'sqrt(2)/2' }],
  ['\\log_{2} 8 =', { answer: '3' }],
  ['\\log_{3} 81 =', { answer: '4' }],
  ['\\log 1000 =', { answer: '3' }],
  ['\\ln e =', { answer: '1' }],
  ['\\ln 1 =', { answer: '0' }],
  ['e^{0} =', { answer: '1' }],
  ['\\log_{10} 100 =', { answer: '2' }],
  ['\\ln(e^{3}) =', { answer: '3' }],
  ['\\sin(0) =', { answer: '0' }],
  ['\\cos(\\pi) =', { answer: '-1' }],
  ['\\sin\\left(\\frac{\\pi}{6}\\right) =', { answer: '1/2' }],
  ['\\cos \\frac{\\pi}{3} =', { answer: '1/2' }],
  ['\\tan\\left(\\frac{\\pi}{4}\\right) =', { answer: '1' }],
  ['\\sin(30^{\\circ}) =', { answer: '1/2' }],
  ['\\cos(60^\\circ) =', { answer: '1/2' }],
  ['\\tan 45^{\\circ} =', { answer: '1' }],
  ['\\sin^2 x + \\cos^2 x =', { answer: '1' }],
  ['\\sin\\frac{\\pi}{2} =', { answer: '1' }],
  ['\\arcsin(1) =', { answer: 'pi/2' }],
  ['2\\sin x \\cos x =', { answer: 'sin(2*x)' }],
  ['(x + 1)^2 =', { answer: 'x^2+2*x+1' }],
  ['(x - 2)(x + 3) =', { answer: 'x^2+x-6' }],
  ['x^2 - 9 =', { answer: '(x-3)*(x+3)' }],
  ['x^2 + 5x + 6 =', { answer: '(x+2)*(x+3)' }],
  ['2x + 3x =', { answer: '5*x' }],
  ['\\frac{x^2 - 1}{x - 1} =', { answer: 'x+1' }],
  ['3(x + 2) - 2(x - 1) =', { answer: 'x+8' }],
  ['(a + b)^2 =', { answer: 'a^2+2*a*b+b^2' }],
  ['\\frac{6x^2}{3x} =', { answer: '2*x' }],
  ['x \\cdot x^3 =', { answer: 'x^4' }],
  ['(2x)^3 =', { answer: '8*x^3' }],
  ['\\frac{1}{x} + \\frac{1}{2x} =', { answer: '3/(2*x)' }],
  ['(x+1)^3 =', { answer: '(x+1)^3' }],
  ['2x + 3 = 11', { solve: ['4'] }],
  ['3x - 7 = 2', { solve: ['3'] }],
  ['5 = 2x - 1', { solve: ['3'] }],
  ['\\frac{x}{3} = 4', { solve: ['12'] }],
  ['4(x - 1) = 2x + 6', { solve: ['5'] }],
  ['0.5x + 2 = 3', { solve: ['2'] }],
  ['\\frac{2x + 1}{3} = 5', { solve: ['7'] }],
  ['7 - x = 3x - 5', { solve: ['3'] }],
  ['3y + 2 = 14', { solve: ['4'], var: 'y' }],
  ['2t - 5 = 9', { solve: ['7'], var: 't' }],
  ['x + x + x = 12', { solve: ['4'] }],
  ['\\frac{x}{2} + \\frac{x}{3} = 10', { solve: ['12'] }],
  ['x^2 - 5x + 6 = 0', { solve: ['2', '3'] }],
  ['x^2 = 16', { solve: ['-4', '4'] }],
  ['x^2 + 2x + 1 = 0', { solve: ['-1'] }],
  ['2x^2 - 8 = 0', { solve: ['-2', '2'] }],
  ['x^2 - 2 = 0', { solve: ['-sqrt(2)', 'sqrt(2)'] }],
  ['x^2 + x - 1 = 0', { solve: ['(-1+sqrt(5))/2', '(-1-sqrt(5))/2'] }],
  ['x^2 + 1 = 0', { solveText: 'no real' }],
  ['3x^2 + 2x - 1 = 0', { solve: ['1/3', '-1'] }],
  ['x^3 - x = 0', { solve: ['-1', '0', '1'] }],
  ['x^3 = 8', { solve: ['2'] }],
  ['x^2 - 6x = -9', { solve: ['3'] }],
  ['(x - 1)(x + 4) = 0', { solve: ['1', '-4'] }],
  ['x^4 - 5x^2 + 4 = 0', { solve: ['-2', '-1', '1', '2'] }],
  ['x(x - 3) = 10', { solve: ['5', '-2'] }],
  ['x^2 - 2 = 0', { solve: ['-sqrt(2)', 'sqrt(2)'], has: '\\sqrt{2}' }],
  ['2x^2 = 3', { solve: ['-sqrt(3/2)', 'sqrt(3/2)'] }],
  ['x^3 = 2', { solve: ['2^(1/3)'], has: '\\sqrt[3]{2}' }],
  ['x^3 = -8', { solve: ['-2'] }],
  ['x^3 - 3x + 1 = 0', { solve: ['-1.87938524', '0.34729636', '1.53208889'] }],
  ['x^5 - x - 1 = 0', { solve: ['1.16730398'] }],
  ['x^2 + x - 1 = 0', { solve: ['(-1+sqrt(5))/2', '(-1-sqrt(5))/2'], has: '\\sqrt{5}' }],
  ['\\sin x = 0.5', { solve: ['pi/6', '5*pi/6'], has: '\\pi' }],
  ['\\cos x = 0', { solve: ['pi/2'], period: 'k\\pi' }],
  ['\\tan x = 1', { solve: ['pi/4'], period: 'k\\pi' }],
  ['2\\sin x = 1', { solve: ['pi/6', '5*pi/6'], period: '2k\\pi' }],
  ['\\log_{2} x = 3', { solve: ['8'] }],
  ['2x + 3 > 7', { solveText: 'x > 2' }],
  ['2x + 3 \\le 7', { solveText: 'x \\le 2' }],
  ['-3x < 6', { solveText: 'x > -2' }],
  ['x^2 - 4 < 0', { solveText: '-2 < x < 2' }],
  ['x^2 - 4 \\geq 0', { solveText: 'x \\le -2\\ \\text{or}\\ x \\ge 2' }],
  ['x^2 \\le 0', { solveText: 'x = 0' }],
  ['x^2 + 1 > 0', { solveText: 'all real' }],
  ['x^2 + 1 < 0', { solveText: 'no real' }],
  ['\\frac{1}{x} > 2', { solveText: '0 < x < \\frac{1}{2}' }],
  ['\\frac{x-1}{x+2} \\ge 0', { solveText: 'x < -2\\ \\text{or}\\ x \\ge 1' }],
  ['x^3 - x > 0', { solveText: '-1 < x < 0\\ \\text{or}\\ x > 1' }],
  ['\\sqrt{x} < 2', { solveText: '0 \\le x < 4' }],
  ['\\ln x > 0', { solveText: 'x > 1' }],
  ['5 > 3', { none: true }],
  ['\\frac{1}{x} = 4', { solve: ['1/4'] }],
  ['\\sqrt{x} = 3', { solve: ['9'] }],
  ['\\sqrt{x + 1} = 3', { solve: ['8'] }],
  ['2^{x} = 32', { solve: ['5'] }],
  ['e^{x} = 1', { solve: ['0'] }],
  ['\\ln x = 0', { solve: ['1'] }],
  ['10^{x} = 1000', { solve: ['3'] }],
  ['\\log_{2} x = 5', { solve: ['32'] }],
  ['|x - 2| = 5', { solve: ['7', '-3'] }],
  ['\\frac{x + 1}{x - 1} = 3', { solve: ['2'] }],
  ['3^{x+1} = 27', { solve: ['2'] }],
  ['\\frac{d}{dx} x^3 =', { answer: '3*x^2' }],
  ['\\frac{d}{dx}(x^2 + 3x) =', { answer: '2*x+3' }],
  ['\\frac{d}{dx} \\sin x =', { answer: 'cos(x)' }],
  ['\\frac{d}{dx} e^{2x} =', { answer: '2*e^(2*x)' }],
  ['\\frac{d}{dx} \\ln x =', { answer: '1/x' }],
  ['\\frac{d}{dx}(x \\sin x) =', { answer: 'sin(x)+x*cos(x)' }],
  ['\\frac{d}{dx} \\frac{1}{x} =', { answer: '-1/x^2' }],
  ['\\frac{d}{dx} \\sqrt{x} =', { answer: '1/(2*sqrt(x))' }],
  ['\\frac{d}{dx} \\cos(3x) =', { answer: '-3*sin(3*x)' }],
  ['\\frac{d}{dx}(x^2 + 1)^3 =', { answer: '6*x*(x^2+1)^2' }],
  ['\\frac{d}{dt} t^4 =', { answer: '4*t^3' }],
  ["f'(x) =", { answer: '2*x' }, ['f(x) = x^2']],
  ['\\int x^2 dx =', { antiderivative: 'x^2' }],
  ['\\int 2x \\, dx =', { antiderivative: '2*x' }],
  ['\\int \\cos x \\, dx =', { antiderivative: 'cos(x)' }],
  ['\\int e^{x} dx =', { antiderivative: 'e^x' }],
  ['\\int \\frac{1}{x} dx =', { antiderivative: '1/x' }],
  ['\\int (3x^2 + 2x) dx =', { antiderivative: '3*x^2+2*x' }],
  ['\\int \\sin(2x) dx =', { antiderivative: 'sin(2*x)' }],
  ['\\int_{0}^{1} x^2 dx =', { answer: '1/3' }],
  ['\\int_{0}^{2} 2x \\, dx =', { answer: '4' }],
  ['\\int_{0}^{\\pi} \\sin x \\, dx =', { answer: '2' }],
  ['\\int_{1}^{e} \\frac{1}{x} dx =', { answer: '1' }],
  ['\\int_{-1}^{1} x^3 dx =', { answer: '0' }],
  ['\\int_0^\\pi \\sin x \\, dx =', { answer: '2' }],
  ['\\int_0^1 x^2 dx =', { answer: '1/3' }],
  ['\\int_0^\\pi x \\sin x dx =', { answer: 'pi' }],
  ['\\int_1^e \\frac{1}{x} dx =', { answer: '1' }],
  ['\\int_0^\\infty e^{-x} dx =', { answer: '1' }],
  ['\\int_0^{\\frac{\\pi}{4}} \\tan\\theta \\, d\\theta =', { answer: 'log(2)/2' }],
  ['\\int \\cos\\theta \\, d\\theta =', { answerText: '\\sin\\left(\\theta\\right)+C' }],
  ['\\int_0^{\\frac{\\pi}{2}} \\tan\\theta \\, d\\theta =', { answerText: '\\infty' }],
  ['\\int_0^1 \\frac{1}{x} dx =', { answerText: '\\infty' }],
  ['\\int_1^\\infty \\frac{1}{x} dx =', { answerText: '\\infty' }],
  ['\\int_0^1 \\frac{1}{\\sqrt{x}} dx =', { answer: '2' }],
  ['\\int_1^\\infty \\frac{1}{x^2} dx =', { answer: '1' }],
  ['\\int_{-1}^{1} \\frac{1}{x^2} dx =', { none: true }],
  ['\\int\\limits_{0}^{1}\\sqrt{1+x^{2}}dx=', { answer: '(sqrt(2)+log(1+sqrt(2)))/2' }],
  ['\\int \\sqrt{1+x^2} dx =', { answerText: '\\frac{x \\sqrt{x^{2}+1}}{2}+\\frac{\\ln\\left|\\sqrt{x^{2}+1}+x\\right|}{2} + C' }],
  ['\\int \\frac{1}{\\sqrt{x^2+4}} dx =', { antiderivative: '1/sqrt(x^2+4)' }],
  ['\\int_2^3 \\frac{1}{\\sqrt{x^2-1}} dx =', { answer: 'log(3+2*sqrt(2))-log(2+sqrt(3))' }],
  ['\\int_0^2 \\sqrt{x^2+2x+5} dx =', { answer: '3*sqrt(13)/2-sqrt(5)/2+2*log(3+sqrt(13))-2*log(1+sqrt(5))' }],
  ['\\int_0^1 e^{x^2} dx =', { answerText: '\\approx1.46265' }],
  ['\\int \\sqrt{1+4x^2} dx = 1', { explain: true }],
  ['\\int x \\, dx = 2', { explain: true }],
  ['\\int \\sqrt{1+4x^2} dx =', { answerText: '\\frac{x \\sqrt{4x^{2}+1}}{2}+\\frac{\\ln\\left|\\sqrt{4x^{2}+1}+2x\\right|}{4} + C' }],
  ['\\int \\frac{1}{x} dx =', { answerText: '\\ln\\left|x\\right| + C' }],
  ['\\int \\frac{2x}{x^2+1} dx =', { answerText: '\\ln\\left(x^{2}+1\\right) + C' }],
  ['\\int x \\sin x \\, dx =', { answerText: '-x \\cos\\left(x\\right)+\\sin\\left(x\\right) + C' }],
  ['\\int \\ln x \\, dx =', { answerText: 'x \\ln\\left(x\\right)-x + C' }],
  ['\\int_0^a x \\, dx = 2', { solve: ['-2', '2'], var: 'a' }],
  ['\\sum_{k=1}^{10} k =', { answer: '55' }],
  ['\\sum_{n=1}^{5} n^2 =', { answer: '55' }],
  ['\\sum_{i=0}^{4} 2^{i} =', { answer: '31' }],
  ['(2 + 3i)(1 - i) =', { has: '5' }],
  ['\\binom{5}{2} =', { answer: '10' }],
  ['\\frac{d^2}{dx^2} x^4 =', { answer: '12*x^2' }],
  ['\\frac{d^{3}}{dx^{3}} \\sin x =', { answer: '-cos(x)' }],
  ['\\gcd(12, 18) =', { answer: '6' }],
  ['\\operatorname{lcm}(4, 6) =', { answer: '12' }],
  ['17 \\mod 5 =', { answer: '2' }],
  ['\\tan^{-1}(1) =', { answer: 'pi/4', has: '\\pi' }],
  ['\\sin^{-1}(0.5) =', { answer: 'pi/6' }],
  ['\\int \\frac{1}{1+x^2} dx =', { antiderivative: '1/(1+x^2)', has: '\\arctan' }],
  ['\\sum_{n=1}^{\\infty} \\frac{1}{n^2} =', { none: true }],
  ["f''(x) =", { answer: '6*x' }, ['f(x) = x^3 - 2x']],
  ['\\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix}^{-1} =', { answerText: '\\begin{pmatrix}-2 & 1 \\\\ \\frac{3}{2} & -\\frac{1}{2}\\end{pmatrix}' }],
  ['\\det \\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix} =', { answer: '-2' }],
  ['\\begin{vmatrix} 2 & 1 \\\\ 5 & 3 \\end{vmatrix} =', { answer: '1' }],
  ['\\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix} \\begin{pmatrix} 5 & 6 \\\\ 7 & 8 \\end{pmatrix} =', { answerText: '\\begin{pmatrix}19 & 22 \\\\ 43 & 50\\end{pmatrix}' }],
  ['\\begin{bmatrix} 1 & 2 \\\\ 3 & 4 \\end{bmatrix}^{2} =', { answerText: '\\begin{pmatrix}7 & 10 \\\\ 15 & 22\\end{pmatrix}' }],
  ['\\left( \\begin{matrix} 1 & 2 \\\\ 3 & 4 \\end{matrix} \\right)^{T} =', { answerText: '\\begin{pmatrix}1 & 3 \\\\ 2 & 4\\end{pmatrix}' }],
  ['f^{2}(2) =', { answer: '49' }, ['f(x) = 3x + 1']],
  ['f^{\\prime}(2) =', { answer: '3' }, ['f(x) = 3x + 1']],
  ['f^\\prime (2) =', { answer: '3' }, ['f(x) = 3x + 1']],
  ['f^{\\prime\\prime}(x) =', { answer: '6*x' }, ['f(x) = x^3']],
  ['f^{-1}(7) =', { answer: '2' }, ['f(x) = 3x + 1']],
  ['g^{-1}(4) =', { none: true }, ['g(x) = x^2']],
  ['\\lim_{x \\to 0} \\frac{\\sin x}{x} =', { answer: '1' }],
  ['\\lim_{x \\to 2} (x^2 + 1) =', { answer: '5' }],
  ['\\lim_{x \\to \\infty} \\frac{1}{x} =', { answer: '0' }],
  ['\\lim_{x \\to 1} \\frac{x^2 - 1}{x - 1} =', { answer: '2' }],
  ['a + 2 =', { answer: '5' }, ['a = 3']],
  ['2a + b =', { answer: '10' }, ['a = 3', 'b = 4']],
  ['f(3) =', { answer: '9' }, ['f(x) = x^2']],
  ['f(2)', { answer: '7' }, ['f(x) = 3x + 1']],
  ['g(f(1)) =', { answer: '4' }, ['f(x) = x + 1', 'g(x) = x^2']],
  ['ax = 12', { solve: ['4'] }, ['a = 3']],
  ['r = 2', { define: true }],
  ['\\pi r^2 =', { answer: '4*pi' }, ['r = 2']],
  ['v_0 + 2 =', { answer: '7' }, ['v_0 = 5']],
  ['c = \\sqrt{a^2 + b^2}', { define: true }, ['a = 3', 'b = 4']],
  ['c =', { answer: '5' }, ['a = 3', 'b = 4', 'c = \\sqrt{a^2 + b^2}']],
  ['2 + 3', { answer: '5' }],
  ['\\frac{1}{2} + \\frac{1}{4}', { answer: '3/4' }],
  ['\\sqrt{16}', { answer: '4' }],
  ['7', { none: true }],
  ['x + 1', { none: true }],
  ['y = x^2', { graph: true }],
  ['y = \\sin x', { graph: true }],
  ['f(x) = 2x + 1', { graph: true }],
  ['x^2 + y^2 = 4', { graph: true }],
  ['y = 2x - 3', { graph: true }],
  ['y = \\frac{1}{x}', { graph: true }],
  ['', { none: true }],
  ['x + y + z = 1', { none: true }],
  ['F = ma', { none: true }],
  ['F =', { answer: '20' }, ['m = 4', 'a = 5', 'F = ma']],
  ['v = \\frac{d}{t}', { none: true }],
  ['E = mc^2', { none: true }],
];

function check(tex, want, defs = []) {
  const scope = Algebra.variables(defs);
  const got = Algebra.respond(tex, scope);
  const fail = (why) => ({ ok: false, got, why });
  if (got && /\d{7,}/.test(got.tex || '')) return fail('long-digit approximation in the answer');
  if (want.has && !(got?.tex || '').includes(want.has)) return fail(`answer lacks ${want.has}`);
  if (want.none) return got === null ? { ok: true } : fail('expected nothing');
  if (want.explain) return got?.type === 'explain' ? { ok: true } : fail(`type ${got?.type}`);
  if (!got) return fail('no response');
  if (want.define) return got.type === 'define' ? { ok: true } : fail(`type ${got.type}`);
  if (want.graph) return got.type === 'graph' ? { ok: true } : fail(`type ${got.type}`);
  if (want.answer !== undefined || want.answerText !== undefined || want.antiderivative !== undefined) {
    if (got.type !== 'answer') return fail(`type ${got.type}`);
    if (want.answerText !== undefined) return got.tex.replace(/\s/g, '') === want.answerText.replace(/\s/g, '') ? { ok: true } : fail('text');
    const e = exactPart(got.tex);
    if (!e) return fail("answer can't be read back");
    if (want.antiderivative !== undefined) {
      if (!/\+\s*C\s*$/.test(got.tex)) return fail('no + C');
      return same(N(`diff(${e},x)`).toString(), want.antiderivative) ? { ok: true } : fail('wrong antiderivative');
    }
    if (same(e, want.answer)) return { ok: true };
    const dec = decimalPart(got.tex);
    if (dec !== null && same(String(dec), want.answer, 1e-4)) return { ok: true };
    return fail('wrong value');
  }
  if (want.solve || want.solveText) {
    if (got.type !== 'solve') return fail(`type ${got.type}`);
    if (want.solveText) return got.tex.includes(want.solveText) ? { ok: true } : fail('text');
    if (want.period && !got.tex.split(/,\\quad|,\s*\\quad/).every((part) => part.trim().endsWith(` + ${want.period}`))) {
      return fail('missing or incorrect period');
    }
    const sols = solutions(got.tex);
    if (sols.some((s) => !s || !s.expr)) return fail("solutions can't be read back");
    const v = want.var || 'x';
    if (sols.some((s) => s.name !== v)) return fail(`solved for ${sols.map((s) => s.name)}`);
    const values = sols.map((s) => evalAt(s.expr, {}));
    const expect = want.solve.map((s) => evalAt(s, {}));
    const tol = sols.some((s) => s.approx) ? 1e-4 : 1e-6;
    const close = (a, b) => Math.abs(a - b) < tol * Math.max(1, Math.abs(a));
    const missing = expect.filter((x) => !values.some((y) => close(x, y)));
    const extra = values.filter((y) => !expect.some((x) => close(x, y)));
    return !missing.length && !extra.length ? { ok: true } : fail(`missing ${missing} extra ${extra}`);
  }
  if (want.has) return { ok: true };
  return fail('bad case');
}

let pass = 0, total = 0;
const failures = [];
for (const [tex, want, defs] of CASES) {
  if (only && !tex.includes(only)) continue;
  total++;
  let r;
  try { r = check(tex, want, defs); } catch (err) { r = { ok: false, why: `threw ${err.message}` }; }
  if (r.ok) pass++;
  else failures.push(`  ✗ ${JSON.stringify(tex)}${defs ? ` [${defs.join('; ')}]` : ''}: ${r.why}; got ${JSON.stringify(r.got ?? null)}`);
  if (verbose) console.log(`${r.ok ? '✓' : '✗'} ${tex}`);
}
const MULTI = [
  [['x + y = 3', 'x - y = 1'], { system: { x: 2, y: 1 } }],
  [['2x + 3y = 12', 'x - y = 1'], { system: { x: 3, y: 2 } }],
  [['3x + 2y = 7', '5x - 4y = 3'], { system: { x: 17 / 11, y: 13 / 11 } }],
  [['a + b + c = 6', 'a - b = 0', 'a + 2c = 9'], { system: { a: 1, b: 1, c: 4 } }],
  [['x + y = 3', 'x + y = 4'], { systemText: 'no solution' }],
  [['x + y = 3', '2x + 2y = 6'], { systemText: 'infinitely many' }],
  [['x^2 + y^2 = 25', 'x - y = 1'], { systemText: 'x = 4,\\ y = 3' }],
  [['y = x^2', 'y = x + 2'], { systemText: 'x = -1,\\ y = 1' }],
  [['2x + 3 = 11', '2x = 8', 'x = 4'], { steps: [null, true, true] }],
  [['2x + 3 = 11', '2x = 14', 'x = 7'], { steps: [null, false, true] }],
  [['(x+1)^2', '= x^2 + 2x + 1'], { steps: [null, true] }],
  [['(x+1)^2', '= x^2 + x + 1'], { steps: [null, false] }],
  [['x^2 - 5x + 6 = 0', '(x-2)(x-3) = 0', 'x = 2'], { steps: [null, true, false] }],
  [['\\frac{x}{2} = 3', 'x = 6'], { steps: [null, true] }],
  [['x + 1 = 2', 'y = 3'], { steps: null }],
];
const WORKING = [
  ['2x + 3 = 11', ['2x &= 8', 'x &= 4']],
  ['\\frac{x}{3} = 4', ['x &= 4 \\cdot 3', 'x &= 12']],
  ['-x + 2 = 5', ['x &= -3']],
  ['x^2 - 5x + 6 = 0', ['b^2 - 4ac &= 1', 'x &= 2 \\quad\\text{or}\\quad 3']],
  ['x^2 + 1 = 0', ['negative: no real solutions']],
  ['x^2 - 6x + 9 = 0', ['zero: one repeated solution', 'x &= 3']],
  ['x^3 = 8', null],
];
const SYSTEM_WORKING = [
  [['x + y = 3', 'x - y = 1'], ['2y &= 2', 'y &= 1', 'x &= 2']],
  [['3x + 2y = 7', '5x - 4y = 3'], ['22y &= 26', 'y &= \\frac{13}{11}', 'x &= \\frac{17}{11}']],
  [['2x + 4y = 10', '3x + 6y = 1'], null],
];
for (const [texs, want] of SYSTEM_WORKING) {
  total++;
  const got = Algebra.systemWorking(texs, {});
  const ok = want === null ? got === null : !!got && want.every((w) => got.includes(w));
  if (ok) pass++;
  else failures.push(`  ✗ system working ${JSON.stringify(texs)}: got ${JSON.stringify(got)}`);
}
for (const [tex, want] of WORKING) {
  if (only && !tex.includes(only)) continue;
  total++;
  const got = Algebra.working(tex, {});
  const ok = want === null ? got === null : !!got && got.startsWith('\\begin{aligned}') && want.every((w) => got.includes(w));
  if (ok) pass++;
  else failures.push(`  ✗ working ${JSON.stringify(tex)}: got ${JSON.stringify(got)}`);
}

const TYPED = [
  ['what is 12*7', { answer: '84' }],
  ['sqrt(2)/2 =', { answer: 'sqrt(2)/2' }],
  ['1/2 + 1/3 =', { answer: '5/6' }],
  ['2(3+4) =', { answer: '14' }],
  ['log(2, 8) =', { answer: '3' }],
  ['log_2 8 =', { answer: '3' }],
  ['5! =', { answer: '120' }],
  ['x**3 when x', { none: true }],
  ['2x+3=11', { solve: ['4'] }],
  ['x^2-5x+6=0', { solve: ['2', '3'] }],
  ['|x-2|<3', { solveText: '-1 < x < 5' }],
  ['solve x^2-4', { solve: ['-2', '2'] }],
  ['roots of x^3-x', { solve: ['-1', '0', '1'] }],
  ['solve x+2y=6 for y', { solveText: 'y = ' }],
  ['factor x^2-1', { answer: '(x-1)*(x+1)', has: '\\left(x-1\\right)' }],
  ['expand (x+1)^3', { answer: 'x^3+3*x^2+3*x+1', has: 'x^{3}' }],
  ['simplify (x^2-1)/(x-1)', { answer: 'x+1' }],
  ['derivative of x^3', { answer: '3*x^2' }],
  ['derivative of sin(t) with respect to t', { answer: 'cos(t)' }],
  ['second derivative of x^4', { answer: '12*x^2' }],
  ['what is the derivative of x^2', { answer: '2*x' }],
  ['d/dx x^2 sin x', { answer: '2*x*sin(x)+x^2*cos(x)' }],
  ['integrate x^2', { antiderivative: 'x^2' }],
  ['integral of sin x dx', { antiderivative: 'sin(x)' }],
  ['integrate x^2 from 0 to 1', { answer: '1/3' }],
  ['integrate x^2 sin x from 0 to pi', { answer: 'pi^2-4', has: '\\pi^{2}' }],
  ['integrate 1/x^2 from -1 to 1', { none: true }],
  ['limit sin(x)/x as x->0', { answer: '1' }],
  ['lim (1+1/n)^n as n -> infinity', { answer: 'e' }],
  ['sum of k^2 for k from 1 to 10', { answer: '385' }],
];
for (const [text, want, defs] of TYPED) {
  if (only && !text.includes(only)) continue;
  total++;
  let r;
  try { r = check(Algebra.fromText(text), want, defs); } catch (err) { r = { ok: false, why: `threw ${err.message}` }; }
  if (r.ok) pass++;
  else failures.push(`  ✗ typed ${JSON.stringify(text)} → ${JSON.stringify(Algebra.fromText(text))}: ${r.why}; got ${JSON.stringify(r.got ?? null)}`);
}
const AS_LATEX = [
  ['sqrt(2)', '\\sqrt{2}'], ['x^2', 'x^{2}'], ['sin x^2', '\\sin x^{2}'], ['sinx', '\\sin x'], ['2pi r', '2 \\pi r'],
  ['x/2+1', '\\frac{x}{2} + 1'], ['e^(2x)', 'e^{2 x}'], ['theta', '\\theta'], ['3*4', '3 \\cdot 4'], ['\\frac{1}{2}', '\\frac{1}{2}'],
];
for (const [text, want] of AS_LATEX) {
  total++;
  const got = Algebra.fromText(text);
  if (got === want) pass++;
  else failures.push(`  ✗ as LaTeX ${JSON.stringify(text)}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`);
}

for (const [texs, want] of MULTI) {
  if (only && !texs.join(' ').includes(only)) continue;
  total++;
  let ok = false, got;
  try {
    if (want.system || want.systemText) {
      got = Algebra.system(texs, {});
      if (want.systemText) ok = !!got && got.tex.includes(want.systemText);
      else ok = !!got && Object.entries(want.system).every(([k, v]) => {
        const m = new RegExp(`${k} = ([^,]*?)(,|$)`).exec(got.tex);
        return m && Math.abs(evalAt(Algebra.toAlgebra(m[1]), {}) - v) < 1e-9;
      });
    } else {
      got = Algebra.steps(texs, {});
      ok = JSON.stringify(got) === JSON.stringify(want.steps);
    }
  } catch (err) { got = `threw ${err.message}`; }
  if (ok) pass++;
  else failures.push(`  ✗ ${JSON.stringify(texs)}: got ${JSON.stringify(got)}`);
}

console.log(failures.join('\n'));
console.log(`\n${pass}/${total} passed (${Math.round((pass / total) * 100)}%)`);
process.exitCode = pass === total ? 0 : 1;
