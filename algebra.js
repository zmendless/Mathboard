const Algebra = (() => {
  const NERDAMER = 'https://cdn.jsdelivr.net/npm/nerdamer@1.1.13/all.min.js';
  const PLOT_VARS = new Set(['x', 'y']);

  let loading = null;
  function load() {
    if (!loading) {
      loading = new Promise((resolve, reject) => {
        if (globalThis.nerdamer) { resolve(); return; }
        const script = document.createElement('script');
        script.src = NERDAMER;
        script.async = true;
        script.onload = () => resolve();
        script.onerror = () => { loading = null; script.remove(); reject(new Error("The algebra library couldn't be loaded.")); };
        document.head.append(script);
      });
    }
    return loading;
  }

  const FUNCS = {
    sin: 'sin', cos: 'cos', tan: 'tan', sec: 'sec', csc: 'csc', cot: 'cot',
    arcsin: 'asin', arccos: 'acos', arctan: 'atan', sinh: 'sinh', cosh: 'cosh', tanh: 'tanh',
    ln: 'log', log: 'log10', exp: 'exp',
  };
  const INVERSE = { sin: 'asin', cos: 'acos', tan: 'atan', sinh: 'asinh', cosh: 'acosh', tanh: 'atanh' };
  const CONSTS = { pi: 'pi', infty: 'Infinity', theta: 'theta', alpha: 'alpha', beta: 'beta', gamma: 'gamma',
    lambda: 'lambda', mu: 'mu', phi: 'phi', omega: 'omega', sigma: 'sigma', tau: 'tau', delta: 'delta' };
  const NUMBERS = new Set(['pi', 'infty']);
  const IGNORED = new Set(['left', 'right', 'displaystyle', 'mathrm', 'mathit', 'mathbf', 'boldsymbol', 'bm', ',', ';', '!', ' ', 'quad', 'qquad', 'big', 'Big', 'bigl', 'bigr', 'limits', 'nolimits']);

  function tokenize(tex) {
    const out = [];
    for (let i = 0; i < tex.length;) {
      const c = tex[i];
      if (/\s/.test(c)) { i++; continue; }
      if (c === '\\') {
        const m = /^\\([A-Za-z]+|.)/.exec(tex.slice(i));
        const name = m ? m[1] : '';
        i += m ? m[0].length : 1;
        if (IGNORED.has(name)) continue;
        if (name === '{' || name === '}') { out.push({ t: name === '{' ? '(' : ')' }); continue; }
        if (name === '%') { out.push({ t: '%' }); continue; }
        if (name === 'text' || name === 'mbox' || name === 'textrm') {
          const words = /^\s*\{([^{}]*)\}/.exec(tex.slice(i));
          if (words) {
            i += words[0].length;
            if (/^\s*of\s*$/i.test(words[1])) out.push({ t: '*' });
          }
          continue;
        }
        if (name === 'circ' || name === 'degree') { out.push({ t: '°' }); continue; }
        if (name === 'begin') {
          const env = /^\s*\{([a-zA-Z*]+)\}/.exec(tex.slice(i));
          if (!env) continue;
          const name2 = env[1], start = i + env[0].length;
          const end = tex.indexOf(`\\end{${name2}}`, start);
          if (end < 0) { out.push({ t: 'bad' }); i = tex.length; continue; }
          let body = tex.slice(start, end);
          if (name2 === 'array') body = body.replace(/^\s*\{[^{}]*\}/, '');
          const rows = body.split(/\\\\/).map((r) => r.trim()).filter(Boolean).map((r) => r.split('&').map((c) => c.trim()));
          out.push({ t: 'matrix', rows, det: name2 === 'vmatrix' });
          i = end + `\\end{${name2}}`.length;
          continue;
        }
        if (name === 'operatorname') {
          const word = /^\s*\{\s*([A-Za-z]+)\s*\}/.exec(tex.slice(i));
          if (word) { i += word[0].length; out.push({ t: 'cmd', v: word[1] }); }
          continue;
        }
        out.push({ t: 'cmd', v: name });
        continue;
      }
      const num = /^\d*\.?\d+/.exec(tex.slice(i));
      if (num) { out.push({ t: 'num', v: num[0] }); i += num[0].length; continue; }
      if (/[A-Za-z]/.test(c)) { out.push({ t: 'var', v: c }); i++; continue; }
      if (c === '’' || c === '′') { out.push({ t: "'" }); i++; continue; }
      out.push({ t: c }); i++;
    }
    return out;
  }

  class Unreadable extends Error {}

  function convert(tokens, fns, bound) {
    let i = 0;
    const peek = (k = 0) => tokens[i + k];
    const take = (t) => { if (peek()?.t !== t) throw new Unreadable(`expected ${t}`); return tokens[i++]; };
    const isCmd = (tok, ...names) => tok?.t === 'cmd' && names.includes(tok.v);
    let integralDepth = 0;

    const variableOf = (tok) => (tok?.t === 'var' ? tok.v : tok?.t === 'cmd' && CONSTS[tok.v] && !NUMBERS.has(tok.v) ? CONSTS[tok.v] : null);
    const atDifferential = () => integralDepth > 0 && peek()?.t === 'var' && peek().v === 'd' && variableOf(peek(1)) !== null;

    function group() {
      if (peek()?.t === '{') { i++; const e = expr(); take('}'); return e; }
      return factor(false);
    }
    function limit() {
      const tok = peek();
      if (tok?.t === 'num' || tok?.t === 'var') { i++; return tok.v; }
      if (tok?.t === 'cmd' && CONSTS[tok.v]) { i++; return CONSTS[tok.v]; }
      return group();
    }

    function expr() {
      let s = '';
      if (peek()?.t === '+' || peek()?.t === '-') s += tokens[i++].t;
      s += term();
      while (peek()?.t === '+' || peek()?.t === '-') {
        const op = tokens[i++].t;
        s += op + term();
      }
      return s;
    }

    const startsFactor = (tok) => tok && (tok.t === 'num' || tok.t === 'var' || tok.t === 'matrix' || tok.t === '(' || tok.t === '[' || tok.t === '{' || tok.t === '|'
      || (tok.t === 'cmd' && !['cdot', 'times', 'div', 'pm', 'mp'].includes(tok.v)));

    function term() {
      let s = factor(true);
      for (;;) {
        if (atDifferential()) break;
        const tok = peek();
        if (tok?.t === '*' || isCmd(tok, 'cdot', 'times')) { i++; s += '*' + factor(true); continue; }
        if (tok?.t === '/' || isCmd(tok, 'div')) { i++; s += '/' + factor(true); continue; }
        if (isCmd(tok, 'mod', 'bmod')) { i++; s = `mod(${s},${factor(true)})`; continue; }
        if (startsFactor(tok) && tok.t !== '|') { s += '*' + factor(true); continue; }
        break;
      }
      return s;
    }

    function bareArgument() {
      let s = factor(false);
      while (startsFactor(peek()) && peek().t !== '|' && !(peek().t === 'cmd' && (FUNCS[peek().v] || peek().v === 'int' || peek().v === 'frac')) && !atDifferential()) {
        s += '*' + factor(false);
      }
      return s;
    }

    function matrixPower(m, p) {
      if (p === 'T') return `transpose(${m})`;
      const n = Number(p.replace(/[()]/g, ''));
      if (!Number.isInteger(n) || Math.abs(n) > 12 || n === 0) throw new Unreadable('matrix power');
      const product = Array(Math.abs(n)).fill(`(${m})`).join('*');
      return n < 0 ? `invert(${product})` : `(${product})`;
    }

    function primeMarks() {
      if (peek()?.t !== '^') return 0;
      if (isCmd(peek(1), 'prime')) { i += 2; return 1; }
      if (peek(1)?.t === '{') {
        let k = 2, n = 0;
        while (isCmd(peek(k), 'prime')) { k++; n++; }
        if (n && peek(k)?.t === '}') { i += k + 1; return n; }
      }
      return 0;
    }

    function degreeMark() {
      if (peek()?.t === '°') { i++; return true; }
      if (peek()?.t === '{' && peek(1)?.t === '°' && peek(2)?.t === '}') { i += 3; return true; }
      return false;
    }

    function higherDerivative() {
      const start = i;
      const num = () => {
        if (peek()?.t !== '^') return null;
        i++;
        if (peek()?.t === 'num') return Number(tokens[i++].v);
        if (peek()?.t === '{' && peek(1)?.t === 'num' && peek(2)?.t === '}') { const n = Number(peek(1).v); i += 3; return n; }
        return null;
      };
      try {
        if (peek()?.t !== '{' || peek(1)?.v !== 'd') return null;
        i += 2;
        const n = num();
        if (!n || peek()?.t !== '}') { i = start; return null; }
        i++;
        if (peek()?.t !== '{' || peek(1)?.v !== 'd' || peek(2)?.t !== 'var') { i = start; return null; }
        const x = peek(2).v;
        i += 3;
        if (num() !== n || peek()?.t !== '}') { i = start; return null; }
        i++;
        return n >= 1 && n <= 6 ? { n, x } : (i = start, null);
      } catch { i = start; return null; }
    }

    function factor(allowCalculus) {
      let base = primary(allowCalculus);
      while (['^', '!', "'", '%', '°'].includes(peek()?.t)) {
        const tok = tokens[i++];
        if (tok.t === '^' && degreeMark()) base = `((${base})*pi/180)`;
        else if (tok.t === '^' && /^(matrix|\(matrix)/.test(base)) base = matrixPower(base, group());
        else if (tok.t === '^') base = `(${base})^(${group()})`;
        else if (tok.t === '!') base = `factorial(${base})`;
        else if (tok.t === '%') base = `((${base})/100)`;
        else if (tok.t === '°') base = `((${base})*pi/180)`;
        else throw new Unreadable('primes');
      }
      return base;
    }

    function primary(allowCalculus) {
      const tok = tokens[i++];
      if (!tok) throw new Unreadable('ended early');
      if (tok.t === 'num') return tok.v;
      if (tok.t === 'matrix') {
        const width = tok.rows[0].length;
        if (!tok.rows.length || tok.rows.some((r) => r.length !== width)) throw new Unreadable('ragged matrix');
        const m = `matrix(${tok.rows.map((r) => `[${r.map((c) => convert(tokenize(c), fns, bound)).join(',')}]`).join(',')})`;
        return tok.det ? `determinant(${m})` : m;
      }
      if (tok.t === 'var') {
        let name = tok.v;
        if (peek()?.t === '_') { i++; name += sub(); }
        let primes = 0, power = null;
        if (fns[name]) {
          for (;;) {
            if (peek()?.t === "'") { i++; primes++; continue; }
            const pr = primeMarks();
            if (pr) { primes += pr; continue; }
            break;
          }
          if (peek()?.t === '^' && !primes) {
            const save = i;
            i++;
            const p = group();
            if (peek()?.t === '(') power = p.replace(/^\((.*)\)$/, '$1'); else i = save;
          }
        }
        if (fns[name] && peek()?.t === '(') {
          i++;
          const arg = expr();
          take(')');
          const { param } = fns[name];
          let body = fns[name].body;
          for (let k = 0; k < primes; k++) body = N()(`diff(${body},${param})`).toString();
          if (power === '-1') {
            const sols = N().solve(`(${body})-(${arg})`, param).symbol.elements.map((e) => e.toString()).filter((e) => !/\bi\b/.test(e));
            if (sols.length !== 1) throw new Unreadable('inverse');
            return `(${sols[0]})`;
          }
          const value = `(${N()(body, { [param]: `(${arg})` }).toString()})`;
          return power === null ? value : `(${value})^(${power})`;
        }
        if (primes) throw new Unreadable('primes');
        return name;
      }
      if (tok.t === '(') { const e = expr(); take(')'); return `(${e})`; }
      if (tok.t === '[') { const e = expr(); take(']'); return `(${e})`; }
      if (tok.t === '{') { const e = expr(); take('}'); return `(${e})`; }
      if (tok.t === '|') { const e = expr(); take('|'); return `abs(${e})`; }
      if (tok.t !== 'cmd') throw new Unreadable(`unexpected ${tok.t}`);
      const v = tok.v;
      if (v === 'frac' || v === 'dfrac' || v === 'tfrac') {
        if (allowCalculus && peek()?.t === '{' && peek(1)?.v === 'd' && peek(2)?.t === '}' && peek(3)?.t === '{'
            && peek(4)?.v === 'd' && peek(5)?.t === 'var' && peek(6)?.t === '}') {
          const x = peek(5).v;
          bound.add(x);
          i += 7;
          const f = term();
          return `diff(${f},${x})`;
        }
        const order = higherDerivative();
        if (allowCalculus && order) {
          bound.add(order.x);
          let f = term();
          for (let k = 0; k < order.n; k++) f = `diff(${f},${order.x})`;
          return f;
        }
        const a = group(), b = group();
        return `((${a})/(${b}))`;
      }
      if (v === 'sqrt') {
        let n = null;
        if (peek()?.t === '[') { i++; n = expr(); take(']'); }
        const a = group();
        return n ? `((${a})^(1/(${n})))` : `sqrt(${a})`;
      }
      if (FUNCS[v]) {
        let power = null, base = null;
        if (v === 'log' && peek()?.t === '_') { i++; base = group(); }
        if (peek()?.t === '^') { i++; power = group(); }
        if (power === '-1' && INVERSE[v]) {
          const arg = peek()?.t === '(' ? primary(false) : bareArgument();
          return `${INVERSE[v]}(${arg})`;
        }
        const arg = peek()?.t === '(' ? primary(false) : bareArgument();
        const f = base === null ? `${FUNCS[v]}(${arg})` : base === '10' ? `log10(${arg})` : `(log(${arg})/log(${base}))`;
        return power ? `(${f})^(${power})` : f;
      }
      if (CONSTS[v]) return CONSTS[v];
      if (v === 'binom' || v === 'dbinom' || v === 'tbinom') {
        const n = group(), k = group();
        return `(factorial(${n})/(factorial(${k})*factorial((${n})-(${k}))))`;
      }
      if (v === 'det') {
        const arg = peek()?.t === '(' ? primary(false) : factor(false);
        return `determinant(${arg})`;
      }
      if (v === 'gcd' || v === 'lcm') {
        take('(');
        const args = [expr()];
        while (peek()?.t === ',') { i++; args.push(expr()); }
        take(')');
        return `${v}(${args.join(',')})`;
      }
      if (v === 'int' && allowCalculus) {
        let lo = null, hi = null;
        for (let k = 0; k < 2; k++) {
          if (peek()?.t === '_') { i++; lo = limit(); }
          else if (peek()?.t === '^') { i++; hi = limit(); }
        }
        integralDepth++;
        const f = expr();
        integralDepth--;
        if (!(peek()?.t === 'var' && peek().v === 'd' && variableOf(peek(1)) !== null)) throw new Unreadable('integral without dx');
        const x = variableOf(peek(1));
        bound.add(x);
        i += 2;
        if (lo !== null && hi !== null) {
          const exact = exactDefinite(f, lo, hi, x);
          if (exact === IMPROPER) throw new Unreadable('improper integral');
          return exact ?? numericDefinite(f, lo, hi, x) ?? `defint(${f},${lo},${hi},${x})`;
        }
        const F = N()(`integrate(${f},${x})`).toString();
        const known = /integrate\(/.test(F) ? tableAntiderivative(f, x) : absoluteLogs(F, f, x);
        return known ? `(${known})+integrate(0,${x})` : `integrate(${f},${x})`;
      }
      if (v === 'lim' && allowCalculus) {
        take('_'); take('{');
        const x = take('var').v;
        if (!isCmd(peek(), 'to', 'rightarrow', 'longrightarrow')) throw new Unreadable('limit without \\to');
        i++;
        const a = expr();
        take('}');
        bound.add(x);
        return `limit(${term()},${x},${a})`;
      }
      if (v === 'sum' && allowCalculus) {
        take('_'); take('{');
        const k = take('var').v; take('=');
        bound.add(k); const lo = expr(); take('}');
        take('^'); const hi = group();
        return `sum(${factor(false)},${k},${lo},${hi})`;
      }
      throw new Unreadable(`unknown \\${v}`);
    }

    function sub() {
      if (peek()?.t === '{') { i++; let s = ''; while (peek() && peek().t !== '}') s += tokens[i++].v ?? ''; take('}'); return s; }
      return tokens[i++]?.v ?? '';
    }

    const result = expr();
    if (i < tokens.length) throw new Unreadable(`left over ${tokens[i].t}`);
    return result;
  }

  function toAlgebra(tex, fns = {}, bound = new Set()) {
    try {
      return convert(tokenize(tex), fns, bound);
    } catch (err) {
      if (err instanceof Unreadable) return null;
      throw err;
    }
  }

  function sides(tex) {
    const parts = [];
    let depth = 0, start = 0;
    for (let i = 0; i < tex.length; i++) {
      const c = tex[i];
      if (c === '\\') { i++; continue; }
      if (c === '{') depth++;
      else if (c === '}') depth--;
      else if (c === '=' && depth === 0) { parts.push(tex.slice(start, i)); start = i + 1; }
    }
    parts.push(tex.slice(start));
    return parts.map((p) => p.trim());
  }

  function relation(tex) {
    const re = /\\(leq|le|geq|ge|lt|gt|leqslant|geqslant)(?![A-Za-z])|<|>|≤|≥/g;
    const found = [];
    let depth = 0;
    for (let i = 0; i < tex.length; i++) {
      const c = tex[i];
      if (c === '{') depth++;
      else if (c === '}') depth--;
      if (depth) continue;
      re.lastIndex = i;
      const m = re.exec(tex);
      if (m && m.index === i) { found.push(m); i += m[0].length - 1; }
      else if (c === '\\') i++;
    }
    if (found.length !== 1 || sides(tex).length !== 1) return null;
    const m = found[0], word = m[1] || m[0];
    const op = { '<': '<', lt: '<', '>': '>', gt: '>', '≤': '<=', le: '<=', leq: '<=', leqslant: '<=', '≥': '>=', ge: '>=', geq: '>=', geqslant: '>=' }[word];
    return [tex.slice(0, m.index).trim(), op, tex.slice(m.index + m[0].length).trim()];
  }

  const IMPROPER = Symbol('improper');
  function exactDefinite(f, lo, hi, x) {
    try {
      const a = Number(N()(lo).evaluate().text('decimals')), b = Number(N()(hi).evaluate().text('decimals'));
      if (Number.isNaN(a) || Number.isNaN(b)) return null;
      if (!freeVars(N()(f).toString()).every((v) => v === x)) {
        if (!Number.isFinite(a) || !Number.isFinite(b)) return null;
        let F = N()(`integrate(${f},${x})`).toString();
        if (/integrate\(/.test(F)) F = tableAntiderivative(f, x) ?? F;
        if (/integrate\(|erf|\bSi\(|\bCi\(|\bEi\(/.test(F)) return null;
        return `((${N()(F, { [x]: `(${hi})` })})-(${N()(F, { [x]: `(${lo})` })}))`;
      }
      if (Number.isFinite(a) && Number.isFinite(b)) {
        const g = N()(f).buildFunction([x]);
        for (let k = 1; k < 400; k++) {
          const y = g(a + ((b - a) * k) / 400);
          if (typeof y !== 'number' || !Number.isFinite(y)) return IMPROPER;
        }
      }
      let F = N()(`integrate(${f},${x})`).toString();
      if (/integrate\(/.test(F)) F = tableAntiderivative(f, x) ?? F;
      if (/integrate\(|erf|\bSi\(|\bCi\(|\bEi\(/.test(F)) return null;
      const Fn = N()(F).buildFunction([x]);
      const limitAt = (e, inward) => {
        const at = Number.isFinite(e)
          ? [1e-3, 1e-6, 1e-9].map((d) => Fn(e + inward * d * Math.max(1, Math.abs(e))))
          : [1e3, 1e6, 1e9].map((r) => Fn(Math.sign(e) * r));
        if (at.some((v) => typeof v !== 'number' || Number.isNaN(v))) return null;
        const [p1, p2, p3] = at;
        if (Number.isFinite(p3) && Math.abs(p3 - p2) <= 1e-5 * Math.max(1, Math.abs(p3))) return { value: p3 };
        if (!Number.isFinite(p3) || (Math.abs(p3) > Math.abs(p2) && Math.abs(p2) > Math.abs(p1) && Math.sign(p3) === Math.sign(p2))) {
          return { infinite: Math.sign(p3) };
        }
        return null;
      };
      const top = limitAt(b, b > a ? -1 : 1), bottom = limitAt(a, b > a ? 1 : -1);
      if (!top || !bottom) return null;
      if (top.infinite || bottom.infinite) {
        const sign = (top.infinite || 0) - (bottom.infinite || 0);
        if (top.infinite && bottom.infinite && sign === 0) return IMPROPER;
        return sign > 0 ? 'Infinity' : '-Infinity';
      }
      if (!Number.isFinite(a) || !Number.isFinite(b)) return null;
      const end = (v) => {
        const t = positiveAbs(N()(F, { [x]: `(${v})` }).toString());
        const n = Number(N()(t).evaluate().text('decimals'));
        return Number.isFinite(n) && Math.abs(n - Math.round(n)) < 1e-12 ? String(Math.round(n)) : t;
      };
      const exact = N()(`(${end(hi)})-(${end(lo)})`).toString();
      const value = Number(N()(exact).evaluate().text('decimals'));
      const expected = top.value - bottom.value;
      if (!Number.isFinite(value) || Math.abs(value - expected) > 1e-4 * Math.max(1, Math.abs(value))) return null;
      return `(${exact})`;
    } catch {
      return null;
    }
  }

  function positiveAbs(e) {
    let out = e;
    for (let at = out.indexOf('abs('); at !== -1; at = out.indexOf('abs(', at + 1)) {
      let depth = 0, end = at + 3;
      for (; end < out.length; end++) {
        if (out[end] === '(') depth++;
        else if (out[end] === ')' && --depth === 0) break;
      }
      const inner = out.slice(at + 4, end);
      try {
        if (!freeVars(inner).length && Number(N()(inner).evaluate().text('decimals')) > 0) out = `${out.slice(0, at)}(${inner})${out.slice(end + 1)}`;
      } catch {}
    }
    return out;
  }

  function absoluteLogs(F, f, x) {
    try {
      if (!/\blog\(/.test(F) || !freeVars(N()(f).toString()).every((v) => v === x)) return null;
      let out = '';
      for (let i = 0; i < F.length;) {
        if (F.startsWith('log(', i) && !/\w/.test(F[i - 1] ?? '')) {
          let depth = 0, end = i + 3;
          for (; end < F.length; end++) {
            if (F[end] === '(') depth++;
            else if (F[end] === ')' && --depth === 0) break;
          }
          const inner = F.slice(i + 4, end);
          const h = N()(inner).buildFunction([x]);
          const alwaysPositive = [-4.1, -2.3, -0.7, 0.3, 1.9, 3.6].every((t) => h(t) > 0);
          out += /^abs\(/.test(inner) || alwaysPositive ? `log(${inner})` : `log(abs(${inner}))`;
          i = end + 1;
        } else {
          out += F[i++];
        }
      }
      const g = N()(f).buildFunction([x]), Fn = N()(out).buildFunction([x]);
      const negatives = [-0.7, -2.3, -4.1].filter((t) => Number.isFinite(g(t)));
      if (!negatives.length) return null;
      const ok = negatives.every((t) => Math.abs((Fn(t + 1e-5) - Fn(t - 1e-5)) / 2e-5 - g(t)) < 1e-5 * Math.max(1, Math.abs(g(t))));
      return ok ? N()(out).toString() : null;
    } catch {
      return null;
    }
  }

  function tableAntiderivative(f, x) {
    try {
      if (!freeVars(N()(f).toString()).every((v) => v === x)) return null;
      const g = N()(f).buildFunction([x]);
      const fraction = (v) => {
        for (let d = 1; d <= 12; d++) if (Math.abs(v * d - Math.round(v * d)) < 1e-9) return `${Math.round(v * d)}/${d}`;
        return null;
      };
      for (const inverse of [false, true]) {
        const q = (t) => (inverse ? 1 / g(t) ** 2 : g(t) ** 2);
        const [q3, q4, q6] = [q(3), q(4), q(6)];
        const a = ((q6 - q4) / 2 - (q4 - q3)) / 3, b = q4 - q3 - 7 * a, c = q3 - 9 * a - 3 * b;
        if (![a, b, c].every(Number.isFinite) || a <= 0) continue;
        if (![5, 8, -5].every((t) => Math.abs(q(t) - (a * t * t + b * t + c)) < 1e-8 * Math.max(1, Math.abs(q(t))))) continue;
        const [A, B, C] = [a, b, c].map(fraction);
        if (!A || !B || !C || Math.abs(c - (b * b) / (4 * a)) < 1e-12) continue;
        const p = `((${A})*${x}^2+(${B})*${x}+(${C}))`, u = `(${x}+(${B})/(2*(${A})))`;
        const ln = `log(abs(sqrt(${A})*${u}+sqrt(${p})))`;
        const F = inverse ? `${ln}/sqrt(${A})` : `${u}*sqrt(${p})/2+((${C})-(${B})^2/(4*(${A})))/(2*sqrt(${A}))*${ln}`;
        const Fn = N()(F).buildFunction([x]);
        const ok = [0.3, 1.7, -0.9, 2.4, -2.1, 3.5, 5.5].filter((t) => q(t) > 0 && g(t) > 0).every((t) => {
          const slope = (Fn(t + 1e-5) - Fn(t - 1e-5)) / 2e-5;
          return Math.abs(slope - g(t)) < 1e-5 * Math.max(1, Math.abs(g(t)));
        });
        if (ok) return N()(F).toString();
      }
    } catch {}
    return null;
  }

  function numericDefinite(f, lo, hi, x) {
    try {
      if (Number.isFinite(Number(N()(`defint(${f},${lo},${hi},${x})`).evaluate().text('decimals')))) return null;
    } catch {}
    try {
      const a = Number(N()(lo).evaluate().text('decimals')), b = Number(N()(hi).evaluate().text('decimals'));
      if (!Number.isFinite(a) || !Number.isFinite(b) || !freeVars(N()(f).toString()).every((v) => v === x)) return null;
      const g = N()(f).buildFunction([x]), n = 2000, h = (b - a) / n;
      let sum = g(a) + g(b);
      for (let k = 1; k < n; k++) sum += (k % 2 ? 4 : 2) * g(a + k * h);
      const value = (sum * h) / 3;
      return Number.isFinite(value) ? `(${Number(value.toPrecision(12))})` : null;
    } catch {
      return null;
    }
  }

  function tidyRoots(e) {
    if (!/sqrt\(/.test(e)) return e;
    try {
      const out = e.replace(/sqrt\(([^()]*(?:\([^()]*\)[^()]*)*)\)/g, (all, inner) => {
        if (!freeVars(inner).length) return all;
        for (const r of [10, 9, 8, 7, 6, 5, 4, 3, 2]) {
          const q = N()(`expand((${inner})/${r * r})`).toString();
          if (!/\//.test(q)) return `(${r}*sqrt(${q}))`;
        }
        return all;
      });
      return out === e ? e : N()(out).toString();
    } catch {
      return e;
    }
  }

  const N = () => globalThis.nerdamer;
  const sub = (e, vars, keep = null) => N()(e, keep ? Object.fromEntries(Object.entries(vars).filter(([k]) => !keep.has(k))) : { ...vars });
  const freeVars = (e) => N()(e).variables().filter((v) => !['pi', 'e', 'i'].includes(v));

  function niceTeX(e) {
    return N()(tidyRoots(e)).toTeX()
      .replace(/\\begin\{vmatrix\}/g, '\\begin{pmatrix}').replace(/\\end\{vmatrix\}/g, '\\end{pmatrix}').replace(/\\cr/g, '\\\\')
      .replace(/\\mathrm\{log\}_\{10\}/g, '\\log_{10}')
      .replace(/\\mathrm\{log\}/g, '\\ln')
      .replace(/\\mathrm\{a(sin|cos|tan)\}/g, '\\arc$1')
      .replace(/\\mathrm\{(sin|cos|tan|sec|csc|cot|sinh|cosh|tanh|exp)\}/g, '\\$1')
      .replace(/\\mathrm\{abs\}\\left\(([^()]*)\\right\)/g, '\\left|$1\\right|')
      .replace(/\\ln\\left\(\\left\|([^|]*)\\right\|\\right\)/g, '\\ln\\left|$1\\right|')
      .replace(/\\frac\{\\left\(((?:(?!\\right\)\}).)*)\\right\)\}/g, (all, inner) =>
        ((inner.match(/\\left\(/g) || []).length === (inner.match(/\\right\)/g) || []).length ? `\\frac{${inner}}` : all))
      .replace(/(\d+|[A-Za-z])\^\{\\frac\{1\}\{(\d+)\}\}/g, '\\sqrt[$2]{$1}')
      .replace(/(\d) \\cdot (?=[A-Za-z\\(])/g, '$1')
      .replace(/([A-Za-z}]) \\cdot (?=[A-Za-z\\])/g, '$1 ')
      .replace(/\\right\) \\cdot (?=[A-Za-z\\])/g, '\\right) ')
      .replace(/\\sqrt\{([^{}]*(?:\{[^{}]*\}[^{}]*)*)\} ([a-z])(?![\w{^])/g, '$2 \\sqrt{$1}')
      .replace(/(e\^\{[^{}]*\}|\\(?:ln|sin|cos|tan)\\left\([^()]*\\right\)) ([a-z](?:\^\{[^{}]*\})?)(?![\w{^])/g, '$2 $1');
  }

  function decimal(e) {
    const text = N()(e).evaluate().text('decimals');
    const n = Number(text);
    if (!Number.isFinite(n)) return null;
    return Number(n.toPrecision(6)).toString();
  }

  function primeFactors(n) {
    let out = '';
    for (let p = 2; p * p <= n; p++) while (n % p === 0) { out += p; n /= p; }
    return n > 1 ? out + n : out;
  }

  function answerTeX(e) {
    if ((approximation(e) || /\b(erf|Si|Ci|Ei)\(/.test(e)) && !freeVars(e).length) return `\\approx ${decimal(e)}`;
    if (/\ba(sin|cos|tan)\(/.test(e) && !freeVars(e).length) {
      const nice = niceNumber(Number(N()(e).evaluate().text('decimals')));
      if (!/\./.test(nice)) return answerTeX(nice);
    }
    const exact = niceTeX(e);
    if (freeVars(e).length) return exact;
    const dec = decimal(e);
    if (dec === null || /^-?\d+(\.\d+)?$/.test(N()(e).toString()) || dec === N()(e).toString()) return exact;
    if (/^-?\d+$/.test(dec)) return dec;
    const frac = /^-?\d+\/(\d+)$/.exec(N()(e).toString());
    const ends = frac && Number(frac[1].replace(/0+$/, '')) > 0 && /^(2|5)*$/.test(primeFactors(Number(frac[1])));
    return `${exact} ${ends ? '=' : '\\approx'} ${dec}`;
  }

  function factorsOf(product) {
    let d = 0;
    for (let i = 1; i < product.length; i++) {
      const c = product[i];
      if (c === '(') d++;
      else if (c === ')') d--;
      else if ((c === '+' || c === '-') && d === 0 && product[i - 1] !== '^' && product[i - 1] !== '*' && product[i - 1] !== '/') return [product];
    }
    const out = [];
    let depth = 0, start = 0;
    for (let i = 0; i <= product.length; i++) {
      const c = product[i];
      if (c === '(') depth++;
      else if (c === ')') depth--;
      else if ((c === '*' && depth === 0) || i === product.length) {
        let f = product.slice(start, i).trim();
        const pow = /^\((.*)\)\^\(?\d+\)?$/.exec(f) || /^([A-Za-z])\^\d+$/.exec(f);
        if (pow) f = pow[1];
        if (f) out.push(f);
        start = i + 1;
      }
    }
    return out;
  }

  function polyCoeffs(e, x) {
    try {
      const cs = N()(`coeffs(${e},${x})`).toString().replace(/^\[|\]$/g, '').split(',').map((c) => c.trim());
      if (!cs.length || cs.some((c) => c === '' || freeVars(c).length)) return null;
      const rebuilt = cs.map((c, k) => `(${c})*${x}^${k}`).join('+');
      if (N()(`expand((${e})-(${rebuilt}))`).toString() !== '0') return null;
      return cs;
    } catch {
      return null;
    }
  }

  function polynomialRoots(e, x) {
    if (!polyCoeffs(e, x)) return null;
    const roots = [];
    let complex = false;
    for (const f of factorsOf(N()(`factor(${e})`).toString())) {
      const cs = polyCoeffs(f, x);
      if (!cs) return null;
      const deg = cs.length - 1;
      if (deg < 1) continue;
      if (deg === 1) { roots.push(N()(`-(${cs[0]})/(${cs[1]})`).toString()); continue; }
      if (deg === 2) {
        const [c, b, a] = cs;
        const disc = N()(`(${b})^2-4*(${a})*(${c})`);
        if (Number(disc.evaluate().text('decimals')) < 0) { complex = true; continue; }
        for (const sign of ['+', '-']) roots.push(N()(`(-(${b})${sign}sqrt(${disc}))/(2*(${a}))`).toString());
        continue;
      }
      if (cs.slice(1, -1).every((c) => N()(c).toString() === '0')) {
        const v = N()(`-(${cs[0]})/(${cs[deg]})`), neg = Number(v.evaluate().text('decimals')) < 0;
        if (deg % 2) roots.push(neg ? `-((${N()(`-(${v})`)})^(1/${deg}))` : `(${v})^(1/${deg})`);
        else if (!neg) { const r = `(${v})^(1/${deg})`; roots.push(r, `-(${r})`); }
        if (deg > 2) complex = true;
        continue;
      }
      const all = polyRootsNumeric(cs.map((c) => Number(N()(c).evaluate().text('decimals'))));
      for (const [re, im] of all) {
        if (Math.abs(im) > 1e-7 * Math.max(1, Math.abs(re))) complex = true;
        else roots.push(niceNumber(re));
      }
    }
    return { roots, complex };
  }

  function polyRootsNumeric(cs) {
    const n = cs.length - 1, lead = cs[n];
    const a = cs.map((c) => c / lead);
    const mul = ([p, q], [r, s]) => [p * r - q * s, p * s + q * r];
    const div = ([p, q], [r, s]) => { const d = r * r + s * s; return [(p * r + q * s) / d, (q * r - p * s) / d]; };
    const at = (z) => { let v = [1, 0]; for (let k = n - 1; k >= 0; k--) { v = mul(v, z); v[0] += a[k]; } return v; };
    let zs = Array.from({ length: n }, (_, k) => { let p = [1, 0]; for (let j = 0; j < k; j++) p = mul(p, [0.4, 0.9]); return p; });
    for (let it = 0; it < 500; it++) {
      let moved = 0;
      zs = zs.map((z, k) => {
        let den = [1, 0];
        zs.forEach((w, j) => { if (j !== k) den = mul(den, [z[0] - w[0], z[1] - w[1]]); });
        const step = div(at(z), den);
        moved = Math.max(moved, Math.hypot(...step));
        return [z[0] - step[0], z[1] - step[1]];
      });
      if (moved < 1e-14) break;
    }
    return zs;
  }

  function niceNumber(v) {
    const near = (a) => Math.abs(a - Math.round(a)) < 1e-9 * Math.max(1, Math.abs(a));
    for (let d = 1; d <= 12; d++) if (near(v * d)) return N()(`${Math.round(v * d)}/${d}`).toString();
    for (const d of [1, 2, 3, 4, 6, 12]) if (near((v / Math.PI) * d) && Math.round((v / Math.PI) * d) !== 0) return N()(`${Math.round((v / Math.PI) * d)}*pi/${d}`).toString();
    return `${Number(v.toPrecision(12))}`;
  }

  function numericRoots(e, x) {
    const f = N()(e).buildFunction([x]);
    const val = (t) => { const y = f(t); return typeof y === 'number' ? y : NaN; };
    const probes = [0.37, 1.91, 2.73, -1.2, 4.4];
    const repeats = (P) => probes.every((t) => { const a = val(t), b = val(t + P); return Number.isFinite(a) && Math.abs(a - b) < 1e-9 * Math.max(1, Math.abs(a)); });
    const period = repeats(Math.PI) ? Math.PI : repeats(2 * Math.PI) ? 2 * Math.PI : 0;
    const [lo, hi, steps] = period ? [0, period, 4000] : [-100, 100, 40000];
    const roots = [];
    const add = (r) => { if (r >= lo - 1e-12 && r < hi - 1e-9 && !roots.some((q) => Math.abs(q - r) < 1e-7)) roots.push(Math.abs(r) < 1e-12 ? 0 : r); };
    const h = (hi - lo) / steps;
    let x0 = lo, y0 = val(x0);
    for (let k = 1; k <= steps; k++) {
      const x1 = lo + k * h, y1 = val(x1);
      if (y0 === 0) add(x0);
      else if (Number.isFinite(y0) && Number.isFinite(y1) && y0 * y1 < 0) {
        let a = x0, b = x1, fa = y0;
        for (let it = 0; it < 80; it++) { const m = (a + b) / 2, fm = val(m); if (fa * fm <= 0) b = m; else { a = m; fa = fm; } }
        const r = (a + b) / 2;
        if (Math.abs(val(r)) < 1e-6 * Math.max(1, Math.abs(y0), Math.abs(y1)) || Math.abs(val(r)) < 1e-9) add(r);
      }
      x0 = x1; y0 = y1;
    }
    for (let k = 1; k < steps; k++) {
      const a = lo + (k - 1) * h, m = lo + k * h, b = lo + (k + 1) * h;
      const fm = Math.abs(val(m));
      if (!(fm < Math.abs(val(a)) && fm <= Math.abs(val(b)) && fm < 1e-3)) continue;
      let l = a, r = b;
      for (let it = 0; it < 100; it++) { const m1 = l + (r - l) / 3, m2 = r - (r - l) / 3; if (Math.abs(val(m1)) < Math.abs(val(m2))) r = m2; else l = m1; }
      const t = (l + r) / 2;
      if (Math.abs(val(t)) < 1e-12) add(t);
    }
    return { roots: roots.sort((p, q) => p - q), period };
  }

  function distinctRoots(roots) {
    const out = [];
    for (const r of roots) {
      const v = Number(N()(r).evaluate().text('decimals'));
      const same = out.findIndex((o) => Math.abs(o.v - v) <= 1e-9 * Math.max(1, Math.abs(v)));
      if (same < 0) out.push({ r, v });
      else if (r.length < out[same].r.length) out[same] = { r, v };
    }
    return out.sort((a, b) => a.v - b.v).map((o) => o.r);
  }

  const approximation = (r) => /\d{7,}/.test(r);

  const FUNCTION_HEAD = /^([A-Za-z])\s*(?:\\left)?\(\s*([A-Za-z])\s*(?:\\right)?\)$/;

  function variables(texs) {
    const vals = {}, fns = {};
    for (const tex of texs) {
      const parts = sides(tex);
      if (parts.length !== 2 || !parts[1]) continue;
      try {
        const head = FUNCTION_HEAD.exec(parts[0]);
        if (head) {
          const [, name, param] = head;
          const body = toAlgebra(parts[1], fns);
          if (!body) continue;
          const others = Object.fromEntries(Object.entries(vals).filter(([k]) => k !== param));
          fns[name] = { param, body: sub(body, others).toString() };
          continue;
        }
        if (!/^[A-Za-z](_\{?\w+\}?)?$/.test(parts[0])) continue;
        const name = toAlgebra(parts[0]), value = toAlgebra(parts[1], fns);
        if (!name || !value) continue;
        const v = sub(value, vals);
        if (freeVars(v.toString()).length) continue;
        vals[name] = v.toString();
      } catch {}
    }
    return { vals, fns };
  }

  const TEXT_FUNCS = {
    sin: '\\sin', cos: '\\cos', tan: '\\tan', sec: '\\sec', csc: '\\csc', cot: '\\cot',
    arcsin: '\\arcsin', arccos: '\\arccos', arctan: '\\arctan', asin: '\\arcsin', acos: '\\arccos', atan: '\\arctan',
    sinh: '\\sinh', cosh: '\\cosh', tanh: '\\tanh', ln: '\\ln', log: '\\log', exp: '\\exp', det: '\\det',
    gcd: '\\gcd', lcm: '\\operatorname{lcm}',
  };
  const TEXT_GREEK = new Set(['alpha', 'beta', 'gamma', 'delta', 'epsilon', 'theta', 'lambda', 'mu', 'pi', 'rho', 'sigma', 'tau', 'phi', 'omega']);
  const TEXT_WORDS = Object.keys(TEXT_FUNCS).concat(['sqrt', 'cbrt', 'abs', 'infinity', 'inf']).sort((a, b) => b.length - a.length);

  const looksLatex = (t) => /\\|[{}]/.test(t);

  function textTokens(src) {
    const out = [];
    const s = src.replace(/\*\*/g, '^').replace(/−/g, '-').replace(/[×·∙]/g, '*').replace(/÷/g, '/')
      .replace(/≤/g, '<=').replace(/≥/g, '>=').replace(/≠/g, '!=').replace(/π/g, ' pi ').replace(/∞/g, ' infinity ')
      .replace(/²/g, '^2').replace(/³/g, '^3').replace(/√/g, ' sqrt ');
    for (let i = 0; i < s.length;) {
      const c = s[i];
      if (/\s/.test(c)) { i++; continue; }
      const num = /^\d*\.?\d+/.exec(s.slice(i));
      if (num) { out.push({ t: 'num', v: num[0] }); i += num[0].length; continue; }
      const word = /^[A-Za-z]+/.exec(s.slice(i));
      if (word) {
        let w = word[0];
        while (w) {
          const lower = w.toLowerCase();
          const known = TEXT_WORDS.find((k) => lower.startsWith(k)) || [...TEXT_GREEK].sort((a, b) => b.length - a.length).find((k) => lower.startsWith(k));
          if (known) { out.push({ t: 'word', v: known }); w = w.slice(known.length); }
          else { out.push({ t: 'var', v: w[0] }); w = w.slice(1); }
        }
        i += word[0].length;
        continue;
      }
      const two = s.slice(i, i + 2);
      if (['<=', '>=', '!=', '->'].includes(two)) { out.push({ t: two }); i += 2; continue; }
      out.push({ t: c });
      i++;
    }
    return out;
  }

  function textToLatex(src) {
    const toks = textTokens(src);
    let i = 0, absDepth = 0;
    const peek = (k = 0) => toks[i + k];
    const take = (t) => { if (peek()?.t !== t) throw new Error(`expected ${t}`); return toks[i++]; };
    const strip = (n) => (n.k === 'paren' ? n.x : n);
    const L = (n) => n.latex;
    const node = (k, latex, x) => ({ k, latex, x });

    function relation() {
      let left = sum();
      const ops = { '=': '=', '<': '<', '>': '>', '<=': '\\le', '>=': '\\ge', '!=': '\\ne' };
      while (ops[peek()?.t]) {
        const op = ops[toks[i++].t];
        const right = sum();
        left = node('rel', `${L(left)} ${op} ${L(right)}`);
      }
      return left;
    }
    function sum() {
      let left = product();
      while (peek()?.t === '+' || peek()?.t === '-') {
        const op = toks[i++].t;
        left = node('sum', `${L(left)} ${op} ${L(product())}`);
      }
      return left;
    }
    const startsFactor = (tok) => tok && (tok.t === 'num' || tok.t === 'var' || tok.t === 'word' || tok.t === '(' || tok.t === '['
      || (tok.t === '|' && absDepth === 0));
    function product() {
      let left = signed();
      for (;;) {
        const tok = peek();
        if (tok?.t === '*') { i++; const r = signed(); left = node('prod', `${L(left)}${/[\d.]$/.test(L(left)) && /^[\d.]/.test(L(r)) ? ' \\cdot ' : ' '}${L(r)}`); continue; }
        if (tok?.t === '/') { i++; const r = signed(); left = node('frac', `\\frac{${L(strip(left))}}{${L(strip(r))}}`); continue; }
        if (startsFactor(tok)) { const r = power(); left = node('prod', `${L(left)}${/[\d.]$/.test(L(left)) && /^[\d.]/.test(L(r)) ? ' \\cdot ' : ' '}${L(r)}`); continue; }
        return left;
      }
    }
    function signed() {
      if (peek()?.t === '-') { i++; return node('neg', `-${L(signed())}`); }
      if (peek()?.t === '+') { i++; return signed(); }
      return power();
    }
    function power() {
      const base = postfix();
      if (peek()?.t !== '^') return base;
      i++;
      const exp = peek()?.t === '-' ? (i++, node('neg', `-${L(power())}`)) : power();
      const b = ['sum', 'prod', 'frac', 'neg', 'rel', 'pow'].includes(base.k) ? `\\left(${L(base)}\\right)` : L(base);
      return node('pow', `${b}^{${L(strip(exp))}}`);
    }
    function postfix() {
      let n = atom();
      for (;;) {
        if (peek()?.t === '!') { i++; n = node('fact', `${L(n)}!`); continue; }
        if (peek()?.t === "'") { i++; n = node(n.k, `${L(n)}'`); continue; }
        if (peek()?.t === '_' ) { i++; const s = atom(); n = node('var', `${L(n)}_{${L(strip(s))}}`); continue; }
        return n;
      }
    }
    function argument() {
      if (peek()?.t === '(') { i++; const a = relation(); take(')'); return a; }
      let a = power();
      while (startsFactor(peek()) && peek().t !== 'word' && peek().t !== '|') a = node('prod', `${L(a)} ${L(power())}`);
      return a;
    }
    function atom() {
      const tok = toks[i++];
      if (!tok) throw new Error('ended early');
      if (tok.t === 'num') return node('num', tok.v);
      if (tok.t === 'var') return node('var', tok.v);
      if (tok.t === '(' || tok.t === '[') { const x = relation(); take(tok.t === '(' ? ')' : ']'); return node('paren', `\\left(${L(x)}\\right)`, x); }
      if (tok.t === '|') { absDepth++; const x = sum(); take('|'); absDepth--; return node('abs', `\\left|${L(x)}\\right|`); }
      if (tok.t !== 'word') throw new Error(`unexpected ${tok.t}`);
      const w = tok.v;
      if (w === 'pi') return node('var', '\\pi');
      if (w === 'infinity' || w === 'inf') return node('var', '\\infty');
      if (TEXT_GREEK.has(w)) return node('var', `\\${w}`);
      if (w === 'sqrt' || w === 'cbrt') { const a = argument(); return node('fn', `\\sqrt${w === 'cbrt' ? '[3]' : ''}{${L(strip(a))}}`); }
      if (w === 'abs') { const a = argument(); return node('abs', `\\left|${L(strip(a))}\\right|`); }
      let head = TEXT_FUNCS[w], exp = '';
      if (w === 'log' && peek()?.t === '_') { i++; head = `\\log_{${L(strip(atom()))}}`; }
      if (peek()?.t === '^') { i++; exp = `^{${L(strip(peek()?.t === '-' ? (i++, node('neg', `-${L(atom())}`)) : atom()))}}`; }
      if (peek()?.t === '(') {
        i++;
        const args = [relation()];
        while (peek()?.t === ',') { i++; args.push(relation()); }
        take(')');
        if (w === 'log' && args.length === 2) return node('fn', `\\log_{${L(strip(args[0]))}}\\left(${L(args[1])}\\right)`);
        return node('fn', `${head}${exp}\\left(${args.map(L).join(', ')}\\right)`);
      }
      const a = argument();
      const wrap = ['sum', 'prod', 'frac', 'neg', 'rel', 'fn'].includes(a.k) || /\s/.test(L(a));
      return node('fn', `${head}${exp}${wrap ? `\\left(${L(a)}\\right)` : ` ${L(a)}`}`);
    }

    const result = relation();
    if (i < toks.length) throw new Error(`left over ${toks[i].t}`);
    return L(result).replace(/\s+/g, ' ').trim();
  }

  const asLatex = (t) => {
    if (looksLatex(t)) return t.trim();
    const ask = /=\s*$/.test(t);
    try { return ask ? `${textToLatex(t.replace(/=\s*$/, ''))} =` : textToLatex(t); } catch { return t.trim(); }
  };
  const isRelation = (t) => /=|<|>|\\le|\\ge|\\ne/.test(t);

  function mainVariable(latex) {
    const letters = (latex.replace(/\\[A-Za-z]+/g, ' ').match(/[A-Za-z]/g) || []).filter((c) => c !== 'e' && c !== 'i' && c !== 'd');
    return letters.includes('x') ? 'x' : letters[0] || 'x';
  }

  function fromText(input) {
    let s = String(input ?? '').trim().replace(/[?.]+$/, '').trim();
    if (!s) return s;
    let m;
    const ci = (re) => re.exec(s);
    if ((m = ci(/^(?:what\s+is|what's|whats|evaluate|calculate|compute|find|find\s+the\s+value\s+of)\s+(?:the\s+)?(.+)$/i))) {
      const e = fromText(m[1]);
      return isRelation(e) ? e : `${e} =`;
    }
    if ((m = ci(/^(?:roots|zeros|zeroes)\s+of\s+(.+)$/i))) return `${asLatex(m[1])} = 0`;
    if ((m = ci(/^solve\s+(.+?)\s+for\s+([A-Za-z])$/i))) {
      const e = asLatex(m[1]);
      return `\\text{solve for } ${m[2]}:\\ ${isRelation(e) ? e : `${e} = 0`}`;
    }
    if ((m = ci(/^solve\s+(.+)$/i))) { const e = asLatex(m[1]); return isRelation(e) ? e : `${e} = 0`; }
    if ((m = ci(/^(factori[sz]e|factor|expand|simplify)\s+(.+)$/i))) {
      const word = m[1].toLowerCase().startsWith('factor') ? 'factor' : m[1].toLowerCase();
      return `\\text{${word}}\\ ${asLatex(m[2])} =`;
    }
    if ((m = ci(/^(?:(second|third)\s+)?(?:(?:the\s+)?derivative\s+of|differentiate|diff)\s+(.+?)(?:\s+(?:with\s+respect\s+to|wrt|w\.r\.t|by)\s+([A-Za-z]))?$/i))) {
      const e = asLatex(m[2]), v = m[3] || mainVariable(e), n = { second: 2, third: 3 }[m[1]?.toLowerCase()] || 1;
      const d = n === 1 ? `\\frac{d}{d${v}}` : `\\frac{d^{${n}}}{d${v}^{${n}}}`;
      return `${d}\\left(${e}\\right) =`;
    }
    if ((m = ci(/^d\/d([A-Za-z])\s*(.+)$/i))) return `\\frac{d}{d${m[1]}}\\left(${asLatex(m[2])}\\right) =`;
    if ((m = ci(/^(?:integrate|integral\s+of|antiderivative\s+of|the\s+integral\s+of)\s+(.+)$/i))) {
      let body = m[1], lo = null, hi = null, v = null;
      let r;
      if ((r = /\s+from\s+(.+?)\s+to\s+(.+)$/i.exec(body))) { lo = r[1]; hi = r[2]; body = body.slice(0, r.index); }
      if ((r = /\s+(?:with\s+respect\s+to|wrt)\s+([A-Za-z])$/i.exec(body))) { v = r[1]; body = body.slice(0, r.index); }
      if ((r = /\s*\bd([A-Za-z])$/.exec(body)) && body.slice(0, r.index).trim()) { v = v || r[1]; body = body.slice(0, r.index); }
      const e = asLatex(body);
      v = v || mainVariable(e);
      const limits = lo !== null ? `_{${asLatex(lo)}}^{${asLatex(hi)}}` : '';
      return `\\int${limits} ${e}\\,d${v} =`;
    }
    if ((m = ci(/^(?:limit|lim)\s+(?:of\s+)?(.+?)\s+(?:as|when)\s+([A-Za-z])\s*(?:->|→|approaches|goes\s+to|tends\s+to|to)\s*(.+)$/i))) {
      return `\\lim_{${m[2]} \\to ${asLatex(m[3])}} ${asLatex(m[1])} =`;
    }
    if ((m = ci(/^sum\s+(?:of\s+)?(.+?)\s*(?:,|\s+for)\s*([A-Za-z])\s*(?:=|from)\s*(.+?)\s+to\s+(.+)$/i))) {
      return `\\sum_{${m[2]}=${asLatex(m[3])}}^{${asLatex(m[4])}} ${asLatex(m[1])} =`;
    }
    if ((m = ci(/^(?:plot|graph|draw|sketch)\s+(.+)$/i))) { const e = asLatex(m[1]); return isRelation(e) ? e : `y = ${e}`; }
    return asLatex(s);
  }

  function boardCommand(tex) {
    const m = /^\s*(?:\\(?:text|mathrm|operatorname|textrm|mbox)\s*\{\s*([A-Za-z ]+?)\s*\}|((?:factor|expand|simplify|solve)(?![A-Za-z])))\s*/.exec(tex);
    if (!m) return null;
    const words = (m[1] || m[2]).toLowerCase().replace(/\s+/g, ' ');
    let rest = tex.slice(m[0].length).replace(/^(?:\\[ ,;:!]|~)+\s*/, '');
    const forVar = /^solve for$/.test(words) ? /^([A-Za-z])\s*:?\s*(?:\\[ ,;:!]\s*)*/.exec(rest) : null;
    if (forVar) return { word: 'solve', v: forVar[1], rest: rest.slice(forVar[0].length) };
    const word = { factor: 'factor', factorise: 'factor', factorize: 'factor', expand: 'expand', simplify: 'simplify', solve: 'solve' }[words];
    return word ? { word, v: null, rest } : null;
  }

  function respond(tex, scope = {}) {
    const { vals = {}, fns = {} } = scope;
    const parts = sides(tex);
    const bound = new Set();
    const read = (t) => toAlgebra(t, fns, bound);
    try {
      const cmd = boardCommand(tex);
      if (cmd) return commandResponse(tex, cmd, scope);
      const rel = parts.length === 1 ? relation(parts[0]) : null;
      if (rel) return inequality(rel, vals, read);
      if (parts.length === 1) {
        const q = read(parts[0]);
        if (!q || /^(\d*\.?\d+|pi|e)$/.test(q)) return null;
        let e = sub(q, vals, bound).toString();
        if (freeVars(e).length || /\b(sum|limit|integrate|defint|diff)\(/.test(e)) return null;
        if (/\bi\b/.test(e)) e = N()(`expand(${e})`).toString();
        return { type: 'answer', tex: `= ${answerTeX(e)}` };
      }
      if (parts.length >= 2 && parts.at(-1) === '') {
        const q = read(parts.at(-2));
        if (!q) return null;
        let e = sub(q, vals, bound).toString();
        if (/integrate\(/.test(q) && !/integrate\(/.test(e)) return { type: 'answer', tex: `${niceTeX(e)} + C` };
        if (freeVars(e).length && /\b(diff|integrate|limit)\(/.test(q)) {
          const forms = [e, N()(`simplify(${e})`).toString(), N()(`expand(${e})`).toString()];
          e = forms.sort((a, b) => niceTeX(a).length - niceTeX(b).length)[0];
        } else if (freeVars(e).length) {
          const simple = N()(`simplify(${e})`).toString();
          const expanded = N()(`expand(${e})`).toString();
          e = simple !== e ? simple : expanded !== e ? expanded : N()(`factor(${e})`).toString();
        }
        if (/\bi\b/.test(e)) e = N()(`expand(${e})`).toString();
        if (/\b(sum|limit|integrate|defint|diff)\(/.test(e)) return null;
        const tex = answerTeX(e);
        return /\bnull\b/.test(tex) ? null : { type: 'answer', tex };
      }
      if (parts.length !== 2 || !parts[0] || !parts[1]) return null;
      if (plot(tex, scope)) return { type: 'graph' };
      if (FUNCTION_HEAD.test(parts[0])) return null;
      const l = read(parts[0]), r = read(parts[1]);
      if (!l || !r) return null;
      if (/\bintegrate\(/.test(l + r)) {
        return { type: 'explain', text: 'An integral without limits has a + C, so it has no single value. Add limits, such as 0 and 1, to work it out.' };
      }
      if (/^[A-Za-z]\w*$/.test(l) && !freeVars(sub(r, vals).toString()).length) {
        return { type: 'define', name: parts[0], value: niceTeX(sub(r, vals).toString()) };
      }
      let x = null, difference = sub(`(${l})-(${r})`, vals, bound).toString();
      const unknowns = freeVars(difference);
      if (unknowns.length === 1) {
        x = unknowns[0];
      } else if (!unknowns.length) {
        const letters = freeVars(N()(`(${l})-(${r})`).toString());
        if (letters.length !== 1) return null;
        x = letters[0];
        difference = sub(`(${l})-(${r})`, vals, new Set([...bound, x])).toString();
      } else {
        return null;
      }
      let real, anyRoots, repeat = '';
      const poly = polynomialRoots(difference, x);
      if (poly) {
        real = poly.roots;
        anyRoots = real.length || poly.complex;
      } else {
        const found = numericRoots(difference, x);
        anyRoots = found.roots.length;
        let { roots, period } = found;
        if (period > 4 && roots.length % 2 === 0) {
          const first = roots.filter((r) => r < Math.PI - 1e-9);
          if (first.length === roots.length / 2 && first.every((r) => roots.some((q) => Math.abs(q - r - Math.PI) < 1e-7))) {
            roots = first;
            period = Math.PI;
          }
        }
        real = roots.map(niceNumber);
        if (period) repeat = Math.abs(period - Math.PI) < 1e-9 ? ' + k\\pi' : ' + 2k\\pi';
        if (!anyRoots) return { type: 'solve', tex: '\\text{no real solutions}' };
      }
      real = distinctRoots(real);
      if (!anyRoots) return { type: 'solve', tex: '\\text{no solution}' };
      if (!real.length) return { type: 'solve', tex: '\\text{no real solutions}' };
      const exact = (s) => !approximation(s) && !/^-?\d+\.\d{4,}/.test(s);
      const shown = (s) => {
        if (repeat && s === '0') return `${x} = ${repeat.slice(3)}`;
        return exact(s) ? `${x} = ${answerTeX(s).split(' \\approx')[0]}${repeat}` : `${x} \\approx ${decimal(s)}${repeat}`;
      };
      return { type: 'solve', tex: real.map(shown).join(',\\quad ') };
    } catch {
      return null;
    }
  }

  function inequality([lt, op, rt], vals, read) {
    const l = read(lt), r = read(rt);
    if (!l || !r) return null;
    const e = sub(`(${l})-(${r})`, vals).toString();
    const unknowns = freeVars(e);
    if (unknowns.length !== 1) return null;
    const x = unknowns[0];
    const f = N()(e).buildFunction([x]);
    const val = (t) => { const y = f(t); return typeof y === 'number' ? y : NaN; };
    const poly = polynomialRoots(e, x);
    const scanned = poly ? null : numericRoots(e, x);
    if (scanned?.period) return null;
    let roots = poly ? distinctRoots(poly.roots) : scanned.roots.map(niceNumber);
    const value = (rt) => Number(N()(rt).evaluate().text('decimals'));
    let points = roots.map((rt) => ({ rt, v: value(rt), root: true }));
    const edges = [];
    let prev = val(-1000);
    for (let k = 1; k <= 20000; k++) {
      const t = -1000 + k * 0.1, y = val(t);
      if (Number.isFinite(prev) !== Number.isFinite(y)) edges.push(t);
      if (Number.isFinite(prev) && Number.isFinite(y) && Math.abs(y - prev) > 1e6) edges.push(t);
      prev = y;
    }
    for (const t of edges) {
      let a = t - 0.1, b = t;
      const fin = (u) => Number.isFinite(val(u)) && Math.abs(val(u)) < 1e6;
      for (let it = 0; it < 60; it++) { const m = (a + b) / 2; if (fin(m) === fin(a)) a = m; else b = m; }
      let v = (a + b) / 2;
      const snapped = Math.round(v * 12) / 12;
      if (Math.abs(v - snapped) < 1e-4) v = snapped;
      if (Math.abs(v) < 1e-12) v = 0;
      if (!points.some((p) => Math.abs(p.v - v) < 1e-5)) points.push({ rt: niceNumber(v), v, root: false });
    }
    points.sort((p, q) => p.v - q.v);
    const strict = op === '<' || op === '>';
    const holds = (t) => { const y = val(t); return Number.isFinite(y) && (op[0] === '<' ? (strict ? y < 0 : y <= 0) : (strict ? y > 0 : y >= 0)); };
    const pieces = [];
    const bounds = [-Infinity, ...points.map((p) => p.v), Infinity];
    for (let k = 0; k + 1 < bounds.length; k++) {
      const a = bounds[k], b = bounds[k + 1];
      const mid = a === -Infinity ? (b === Infinity ? 0 : b - 1) : b === Infinity ? a + 1 : (a + b) / 2;
      pieces.push(holds(mid));
    }
    const at = points.map((p) => (p.root ? !strict && Number.isFinite(val(p.v)) : holds(p.v)));
    const out = [];
    let start = null, startClosed = false;
    const tex = (p) => (approximation(p.rt) || /^-?\d+\.\d{4,}/.test(p.rt) ? decimal(p.rt) : niceTeX(p.rt));
    for (let k = 0; k < pieces.length; k++) {
      if (pieces[k] && start === null) { start = k; startClosed = k > 0 && at[k - 1]; }
      const closes = pieces[k] && (k === pieces.length - 1 || !(at[k] && pieces[k + 1]) || !pieces[k + 1]);
      if (pieces[k] && k < points.length && at[k] && pieces[k + 1]) continue;
      if (closes) {
        out.push({ a: start === 0 ? null : points[start - 1], aClosed: startClosed, b: k === points.length ? null : points[k], bClosed: k < points.length && at[k] });
        start = null;
      }
    }
    points.forEach((p, k) => { if (at[k] && !pieces[k] && !pieces[k + 1]) out.push({ point: p }); });
    if (!out.length) return { type: 'solve', tex: '\\text{no real solutions}' };
    if (out.length === 1 && !out[0].point && !out[0].a && !out[0].b) return { type: 'solve', tex: `\\text{all real } ${x}` };
    const shown = out.sort((p, q) => (p.point?.v ?? p.a?.v ?? -Infinity) - (q.point?.v ?? q.a?.v ?? -Infinity)).map((iv) => {
      if (iv.point) return `${x} = ${tex(iv.point)}`;
      if (!iv.a) return `${x} ${iv.bClosed ? '\\le' : '<'} ${tex(iv.b)}`;
      if (!iv.b) return `${x} ${iv.aClosed ? '\\ge' : '>'} ${tex(iv.a)}`;
      return `${tex(iv.a)} ${iv.aClosed ? '\\le' : '<'} ${x} ${iv.bClosed ? '\\le' : '<'} ${tex(iv.b)}`;
    });
    return { type: 'solve', tex: shown.join('\\ \\text{or}\\ ') };
  }

  function working(tex, scope = {}) {
    const { vals = {}, fns = {} } = scope;
    try {
      const parts = sides(tex);
      if (parts.length !== 2 || !parts[0] || !parts[1]) return null;
      const l = toAlgebra(parts[0], fns), r = toAlgebra(parts[1], fns);
      if (!l || !r) return null;
      let e = N()(`expand((${sub(`(${l})-(${r})`, vals)}))`).toString();
      let unknowns = freeVars(e);
      if (!unknowns.length) {
        const letters = freeVars(N()(`(${l})-(${r})`).toString());
        if (letters.length !== 1) return null;
        e = N()(`expand((${sub(`(${l})-(${r})`, vals, new Set(letters))}))`).toString();
        unknowns = freeVars(e);
      }
      if (unknowns.length !== 1) return null;
      const x = unknowns[0];
      const cs = polyCoeffs(e, x);
      if (!cs || cs.length < 2 || cs.length > 3) return null;
      const t = (v) => niceTeX(v);
      const num = (v) => Number(N()(v).evaluate().text('decimals'));
      const rows = [];
      const why = (text, maths = '') => `\\qquad \\text{${text}}${maths}`;
      const block = () => `\\begin{aligned} ${rows.join(' \\\\ ')} \\end{aligned}`;
      if (cs.length === 2) {
        const [b0, a1] = cs;
        const rhs = N()(`-(${b0})`).toString(), sol = N()(`(${rhs})/(${a1})`).toString(), A = num(a1);
        rows.push(`${A === 1 ? '' : A === -1 ? '-' : t(a1)}${x} &= ${t(rhs)} ${why(`terms in ${x} on the left, numbers on the right`)}`);
        if (A === -1) rows.push(`${x} &= ${t(sol)} ${why('times ', '-1')}`);
        else if (A !== 1 && Number.isInteger(1 / A)) rows.push(`${x} &= ${t(rhs)} \\cdot ${1 / A} ${why('multiply by ', String(1 / A))}`);
        else if (A !== 1) rows.push(`${x} &= \\frac{${t(rhs)}}{${t(a1)}} ${why('divide by ', t(a1))}`);
        if (A !== 1 && A !== -1) rows.push(`${x} &= ${answerTeX(sol)}`);
        return block();
      }
      const [c, b, a] = cs;
      const std = N()(`(${a})*${x}^2+(${b})*${x}+(${c})`).toString();
      rows.push(`${t(std)} &= 0 ${why('standard form: ', `a = ${t(a)},\\ b = ${t(b)},\\ c = ${t(c)}`)}`);
      rows.push(`${x} &= \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}`);
      const disc = N()(`(${b})^2-4*(${a})*(${c})`).toString();
      rows.push(`b^2 - 4ac &= ${t(disc)} ${why(num(disc) < 0 ? 'negative: no real solutions' : num(disc) === 0 ? 'zero: one repeated solution' : 'positive: two solutions')}`);
      if (num(disc) < 0) return block();
      const negB = N()(`-(${b})`).toString(), twoA = N()(`2*(${a})`).toString();
      rows.push(`${x} &= \\frac{${t(negB)} \\pm \\sqrt{${t(disc)}}}{${t(twoA)}}`);
      const roots = distinctRoots(num(disc) === 0 ? [N()(`(${negB})/(${twoA})`).toString()]
        : ['-', '+'].map((sg) => N()(`((${negB})${sg}sqrt(${disc}))/(${twoA})`).toString()));
      rows.push(`${x} &= ${roots.map((rt) => answerTeX(rt)).join(' \\quad\\text{or}\\quad ')}`);
      return block();
    } catch {
      return null;
    }
  }

  function systemWorking(texs, scope = {}) {
    if (texs.length !== 2) return null;
    try {
      const eqs = differences(texs, scope);
      if (!eqs) return null;
      const names = [...new Set(eqs.flatMap((e) => freeVars(e)))].sort();
      if (names.length !== 2) return null;
      const rows2 = eqs.map((e) => linearCoeffs(e, names));
      if (!rows2.every(Boolean)) return null;
      const [[a1, b1, k1], [a2, b2, k2]] = rows2;
      const c1 = -k1, c2 = -k2;
      if (![a1, b1, c1, a2, b2, c2].every((v) => Number.isInteger(v))) return null;
      const det = a1 * b2 - a2 * b1;
      if (det === 0 || a1 === 0 || a2 === 0) return null;
      const [x, y] = names;
      const term = (a, v, first) => (a === 0 ? '' : `${first ? (a < 0 ? '-' : '') : a < 0 ? ' - ' : ' + '}${Math.abs(a) === 1 ? '' : Math.abs(a)}${v}`);
      const line = (a, b, c) => `${term(a, x, true)}${term(b, y, a === 0)} &= ${c}`;
      const g = (p, q) => (q ? g(q, p % q) : Math.abs(p));
      const l = Math.abs(a1 * a2) / g(a1, a2), m1 = l / a1, m2 = l / a2;
      const rows = [`${line(a1, b1, c1)} \\qquad (1)`, `${line(a2, b2, c2)} \\qquad (2)`];
      const by = m1 * b1 - m2 * b2, bc = m1 * c1 - m2 * c2;
      const scale = (m, n) => (m === 1 ? `(${n})` : m === -1 ? `-(${n})` : `${m}\\cdot(${n})`);
      rows.push(`${by === 1 ? '' : by === -1 ? '-' : by}${y} &= ${bc} \\qquad \\text{${'subtract'}: }${scale(m1, 1)} - ${scale(m2, 2)}`.replace('- -', '+ '));
      const yv = rational(bc / by);
      rows.push(`${y} &= ${niceTeX(yv)}`);
      const xv = rational((c1 - b1 * (bc / by)) / a1);
      rows.push(`${x} &= ${niceTeX(xv)} \\qquad \\text{put } ${y} = ${niceTeX(yv)} \\text{ into (1)}`);
      return `\\begin{aligned} ${rows.join(' \\\\ ')} \\end{aligned}`;
    } catch {
      return null;
    }
  }

  function rational(v, maxDen = 1000) {
    if (Math.abs(v - Math.round(v)) < 1e-9) return String(Math.round(v));
    let [h0, h1, k0, k1, x] = [0, 1, 1, 0, Math.abs(v)];
    for (let it = 0; it < 30; it++) {
      const a = Math.floor(x);
      [h0, h1] = [h1, a * h1 + h0];
      [k0, k1] = [k1, a * k1 + k0];
      if (k1 > maxDen) break;
      if (Math.abs(h1 / k1 - Math.abs(v)) < 1e-9 * Math.max(1, Math.abs(v))) return `${v < 0 ? '-' : ''}${h1}/${k1}`;
      if (x - a < 1e-12) break;
      x = 1 / (x - a);
    }
    return niceNumber(v);
  }

  function differences(texs, scope) {
    const { vals = {}, fns = {} } = scope;
    const out = [];
    for (const tex of texs) {
      const parts = sides(tex);
      if (parts.length !== 2 || !parts[0] || !parts[1]) return null;
      const l = toAlgebra(parts[0], fns), r = toAlgebra(parts[1], fns);
      if (!l || !r) return null;
      out.push(sub(`(${l})-(${r})`, vals).toString());
    }
    return out;
  }

  function linearCoeffs(e, names) {
    const zero = Object.fromEntries(names.map((n) => [n, '0']));
    const c = Number(N()(e, zero).evaluate().text('decimals'));
    const a = names.map((n) => {
      const d = N()(`diff(${e},${n})`).toString();
      return freeVars(d).length ? NaN : Number(N()(d).evaluate().text('decimals'));
    });
    if (![c, ...a].every(Number.isFinite)) return null;
    const rebuilt = names.map((n, k) => `(${a[k]})*${n}`).join('+') + `+(${c})`;
    const rest = N()(`expand((${e})-(${rebuilt}))`).evaluate().text('decimals');
    return Math.abs(Number(rest)) < 1e-9 ? [...a, c] : null;
  }

  function system(texs, scope = {}) {
    if (texs.length < 2 || texs.length > 4) return null;
    try {
      const eqs = differences(texs, scope);
      if (!eqs) return null;
      const names = [...new Set(eqs.flatMap((e) => freeVars(e)))].sort();
      if (names.length !== eqs.length) return null;
      const rows = eqs.map((e) => linearCoeffs(e, names));
      if (rows.every(Boolean)) return linearSystem(rows, names);
      if (names.length === 2) return pairSystem(eqs, names);
      return null;
    } catch {
      return null;
    }
  }

  function linearSystem(rows, names) {
    const n = names.length, m = rows.map((r) => [...r.slice(0, n), -r[n]]);
    let rank = 0;
    const pivots = [];
    for (let col = 0; col < n && rank < n; col++) {
      let best = rank;
      for (let r = rank; r < n; r++) if (Math.abs(m[r][col]) > Math.abs(m[best][col])) best = r;
      if (Math.abs(m[best][col]) < 1e-12) continue;
      [m[rank], m[best]] = [m[best], m[rank]];
      for (let r = 0; r < n; r++) {
        if (r === rank) continue;
        const f = m[r][col] / m[rank][col];
        for (let k = col; k <= n; k++) m[r][k] -= f * m[rank][k];
      }
      pivots.push(col);
      rank++;
    }
    const inconsistent = m.slice(rank).some((r) => Math.abs(r[n]) > 1e-9);
    if (inconsistent) return { type: 'solve', tex: '\\text{no solution}' };
    if (rank < n) return { type: 'solve', tex: '\\text{infinitely many solutions}' };
    const values = new Array(n);
    pivots.forEach((col, r) => { values[col] = m[r][n] / m[r][col]; });
    return { type: 'solve', tex: names.map((name, k) => `${name} = ${niceTeX(rational(values[k]))}`).join(',\\quad ') };
  }

  function pairSystem(eqs, names) {
    for (const [i, j] of [[0, 1], [1, 0]]) {
      for (const [v, u] of [[names[0], names[1]], [names[1], names[0]]]) {
        const d = N()(`diff(${eqs[i]},${v})`).toString();
        if (freeVars(d).includes(v)) continue;
        const forms = N().solve(eqs[i], v).symbol.elements.map((s) => s.toString()).filter((s) => !/\bi\b/.test(s));
        if (forms.length !== 1) continue;
        const single = N()(eqs[j], { [v]: `(${forms[0]})` }).toString();
        if (freeVars(single).some((n) => n !== u)) continue;
        const poly = polynomialRoots(single, u);
        const us = poly ? poly.roots : numericRoots(single, u).roots.map(niceNumber);
        const pairs = distinctRoots(us).map((r) => {
          const other = N()(forms[0], { [u]: `(${r})` }).toString();
          const shownR = approximation(r) ? `\\approx ${decimal(r)}` : `= ${niceTeX(r)}`;
          const vv = N()(`simplify(${other})`).toString();
          const shownV = approximation(vv) || /\d+\.\d{4,}/.test(vv) ? `\\approx ${decimal(vv)}` : `= ${niceTeX(vv)}`;
          const byName = { [u]: `${u} ${shownR}`, [v]: `${v} ${shownV}` };
          return `${byName[names[0]]},\\ ${byName[names[1]]}`;
        });
        if (!pairs.length) return { type: 'solve', tex: '\\text{no real solutions}' };
        return { type: 'solve', tex: pairs.join(';\\quad ') };
      }
    }
    return null;
  }

  function rootValues(e, x) {
    const poly = polynomialRoots(e, x);
    const roots = poly ? poly.roots.map((r) => Number(N()(r).evaluate().text('decimals'))) : numericRoots(e, x).roots;
    return [...new Set(roots.map((r) => Math.round(r * 1e7) / 1e7))].sort((a, b) => a - b);
  }

  function steps(texs, scope = {}) {
    if (texs.length < 2) return null;
    const { vals = {}, fns = {} } = scope;
    try {
      const kinds = texs.map((tex) => {
        const parts = sides(tex.trim());
        if (parts.length === 2 && parts[0] === '' && parts[1]) return { expr: toAlgebra(parts[1], fns), cont: true };
        if (parts.length === 1) return { expr: toAlgebra(parts[0], fns) };
        if (parts.length === 2 && parts[0] && parts[1]) {
          const l = toAlgebra(parts[0], fns), r = toAlgebra(parts[1], fns);
          return l && r ? { eq: sub(`(${l})-(${r})`, vals).toString() } : {};
        }
        return {};
      });
      if (kinds.every((k) => k.eq)) {
        const vars = kinds.map((k) => freeVars(k.eq));
        if (!vars.every((v) => v.length === 1 && v[0] === vars[0][0])) return null;
        const x = vars[0][0];
        const sets = kinds.map((k) => rootValues(k.eq, x));
        return sets.map((set, i) => (i === 0 ? null : set.length === sets[i - 1].length && set.every((r, k) => Math.abs(r - sets[i - 1][k]) < 1e-6)));
      }
      if (kinds.every((k, i) => k.expr && (i === 0 || k.cont))) {
        const exprs = kinds.map((k) => sub(k.expr, vals).toString());
        return exprs.map((e, i) => (i === 0 ? null : sameValue(exprs[i - 1], e)));
      }
      return null;
    } catch {
      return null;
    }
  }

  function sameValue(a, b) {
    const names = [...new Set([...freeVars(a), ...freeVars(b)])];
    const pts = [0.7, 1.3, 2.1, -0.4, 3.7, 0.29];
    let compared = 0;
    for (let k = 0; k < pts.length; k++) {
      const at = Object.fromEntries(names.map((n, j) => [n, String(pts[(k + j) % pts.length])]));
      const x = Number(N()(a, at).evaluate().text('decimals')), y = Number(N()(b, at).evaluate().text('decimals'));
      if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
      compared++;
      if (Math.abs(x - y) > 1e-7 * Math.max(1, Math.abs(x), Math.abs(y))) return false;
    }
    return compared > 0;
  }

  function commandResponse(tex, { word, v, rest }, scope) {
    const { vals = {}, fns = {} } = scope;
    if (word === 'solve' && !v) return respond(rest, scope);
    const bound = new Set();
    if (word === 'solve') {
      const parts = sides(rest);
      if (parts.length !== 2 || !parts[0] || !parts[1]) return null;
      const l = toAlgebra(parts[0], fns, bound), r = toAlgebra(parts[1], fns, bound);
      if (!l || !r) return null;
      const diff = sub(`(${l})-(${r})`, vals, new Set([v])).toString();
      if (!freeVars(diff).includes(v)) return null;
      if (freeVars(diff).length === 1) return respond(rest, scope);
      const sols = N().solve(diff, v).symbol.elements.map((e) => e.toString()).filter((e) => !/\bi\b/.test(e));
      if (!sols.length) return { type: 'solve', tex: '\\text{no solution}' };
      return { type: 'solve', tex: [...new Set(sols)].map((e) => `${v} = ${niceTeX(e)}`).join(',\\quad ') };
    }
    const body = rest.replace(/=\s*$/, '').trim();
    const q = toAlgebra(body, fns, bound);
    if (!q) return null;
    const e = sub(q, vals, bound).toString();
    const result = N()(`${word}(${e})`).toString();
    const shown = freeVars(result).length ? niceTeX(result) : answerTeX(result);
    return { type: 'answer', tex: /=\s*$/.test(tex) ? shown : `= ${shown}` };
  }

  function plot(tex, scope = {}) {
    const { vals = {}, fns = {} } = scope;
    const parts = sides(tex);
    if (parts.length !== 2) return null;
    const known = Object.fromEntries(Object.entries(vals).filter(([k]) => !PLOT_VARS.has(k)));
    try {
      let lhs = parts[0];
      if (FUNCTION_HEAD.exec(lhs)?.[2] === 'x') lhs = 'y';
      const l = toAlgebra(lhs, fns), r = toAlgebra(parts[1], fns);
      if (!l || !r) return null;
      if (l === 'y') {
        const e = sub(r, known);
        const free = freeVars(e.toString());
        if (free.length !== 1 || free[0] !== 'x') return null;
        return { kind: 'y', f: e.buildFunction(['x']) };
      }
      const e = sub(`(${l})-(${r})`, known);
      const free = freeVars(e.toString());
      if (free.length !== 2 || !free.includes('x') || !free.includes('y')) return null;
      const dy = N()(`diff(${e},y)`).toString();
      if (!freeVars(dy).includes('y') && dy !== '0') {
        try {
          const forms = N().solve(e.toString(), 'y').symbol.elements.map((s) => s.toString());
          if (forms.length === 1 && !freeVars(forms[0]).includes('y')) return { kind: 'y', f: N()(forms[0]).buildFunction(['x']) };
        } catch {}
      }
      return { kind: 'implicit', F: e.buildFunction(['x', 'y']) };
    } catch {
      return null;
    }
  }

  const ready = () => !!globalThis.nerdamer;

  return { load, ready, variables, respond, plot, toAlgebra, sides, system, steps, working, systemWorking, fromText };
})();

if (typeof module === 'object') module.exports = Algebra;
