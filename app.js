(() => {
  const PEN_DEFAULTS = [
    { id: 'marker', name: 'Marker', kind: 'pen', color: '#1d5fd1', size: 12, stabilizer: 30, smoothing: 8,
      cornerAngle: 180, thinning: 0, taperStart: 40, taperEnd: 40 },
    { id: 'fine', name: 'Fine pen', kind: 'pen', retired: true, color: '#1f2328', size: 3, stabilizer: 2, smoothing: 3,
      cornerAngle: 80, thinning: 0.45, taperStart: 6, taperEnd: 10 },
    { id: 'red', name: 'Red pen', kind: 'pen', retired: true, color: '#d1361d', size: 5, stabilizer: 10, smoothing: 5,
      cornerAngle: 80, thinning: 0.3, taperStart: 12, taperEnd: 18 },
    { id: 'highlighter', name: 'Highlighter', kind: 'highlighter', color: '#ffd400', size: 22, stabilizer: 10,
      smoothing: 6, cornerAngle: 180, thinning: 0, taperStart: 0, taperEnd: 0, nibAngle: 75, nibEdge: 0.16 },
    { id: 'nib', name: 'Calligraphy nib', kind: 'pen', color: '#1f2328', size: 12, stabilizer: 14, smoothing: 4,
      cornerAngle: 80, thinning: 0, taperStart: 3, taperEnd: 6, nibAngle: 40 },
    { id: 'fountain', name: 'Fountain pen', kind: 'pen', retired: true, color: '#1f2328', size: 4, stabilizer: 12, smoothing: 5,
      cornerAngle: 80, thinning: 0.45, taperStart: 6, taperEnd: 12 },
    { id: 'brush', name: 'Brush pen', kind: 'pen', retired: true, color: '#1f2328', size: 14, stabilizer: 20, smoothing: 6,
      cornerAngle: 120, thinning: 0.65, taperStart: 30, taperEnd: 50 },
  ];
  PEN_DEFAULTS.find((p) => p.id === 'highlighter').straight = false;
  const PEN_FIELDS = ['color', 'size', 'stabilizer', 'smoothing', 'cornerAngle', 'thinning', 'taperStart', 'taperEnd', 'nibAngle', 'straight'];
  const INVERT = 'invert';
  const INK_COLORS = [['#1f2328', 'Black'], ['#1d5fd1', 'Blue'], ['#d1361d', 'Red'], ['#178a3c', 'Green'], [INVERT, 'Invert']];
  const HIGHLIGHT_COLORS = [['#ffd400', 'Yellow'], ['#7ee07e', 'Green'], ['#ff8fc7', 'Pink'], ['#7cc7ff', 'Blue']];
  const px = (v) => (v ? `${v} px` : 'off');
  const SLIDERS = [
    { key: 'size', label: 'Thickness', min: 1, max: 40, step: 0.5, lo: 0.5, hi: 400, fmt: (v) => `${v} px` },
    { key: 'stabilizer', label: 'Stabiliser', min: 0, max: 60, step: 1, lo: 0, hi: 300, fmt: px },
    { key: 'nibAngle', label: 'Nib angle', min: 0, max: 175, step: 5, lo: 0, hi: 179, fmt: (v) => `${v}°`, reshape: true },
  ];
  const THICKNESS_PRESETS = { marker: [5, 12, 20], nib: [6, 12, 18], highlighter: [12, 22, 32] };
  const SHARP_ENDS = 40;

  const REST_MS = 80;
  const REEL_PER_FRAME = 0.2;
  const SPEED_WINDOW_MS = 40;
  const CURSOR_HISTORY = 400;
  const TURN_SPAN_PER_PX = 1.5;
  const MIN_TURN_SPAN = 14;
  const TURN_IGNORE = 0.25;
  const TURN_FULL = 0.7;
  const MIN_STRING = 0.1;
  const STRING_GROW = 0.25;
  const STRING_SHRINK = 1;
  const PATH_SLACK = 3; // px: how far the brush's target must be before it moves (pull)
  const SNAP_HOLD_MS = 550;
  const SNAP_MAX_LENGTH = 5000;
  const SNAP_STILL_PX = 6;
  const DOT_SNAP_PX = 24;
  const SHAPE_DOT_SNAP = 0.6;
  const SNAP_CANCEL_PX = 10;
  const HIGHLIGHT_ALPHA = 0.35;
  const NOTE_COLOR = '#ffe98a';
  const NOTE_COLORS = [[NOTE_COLOR, 'Yellow'], ['#ffc6dc', 'Pink'], ['#bfe3ff', 'Blue'], ['#c6efc4', 'Green'],
    ['#ffd2a8', 'Orange'], ['#dcd0ff', 'Lilac']];
  const NOTE_COLOR_KEY = 'wb.noteColor';
  const PAPER_TEMPLATES = [['dots', 'Dotted'], ['lines', 'Lined'], ['grid', 'Squared'], ['blank', 'Blank']];
  const PAPER_COLORS = [['#ffffff', 'White'], ['#fbf6ea', 'Cream'], ['#fff4c4', 'Yellow'], ['#f0f1f3', 'Grey'],
    ['#e9f4ec', 'Mint'], ['#e8f0fb', 'Blue']];
  const DEFAULT_PAPER = { template: 'dots', color: '#ffffff' };
  const PAPER_LINE = 1.5;
  const COLORS_KEY = 'wb.colors.v1';
  const MAX_SWATCHES = 8;
  const HEX = /^#[0-9a-f]{6}$/i;
  const NOTE_SIZE = 200;
  const ATTACH_PX = 14;
  const CENTRE_SNAP_PX = 8;
  const CONNECTOR_GAP = 6;
  const FILL_ALPHA = 0.22;
  const ERASER_RADIUS = 8;
  const MAX_IMAGE_PX = 2400;
  const MAX_IMAGE_CHARS = 16e6;
  const MAX_TEX_CHARS = 2000;
  const GRAPH_W = 360, GRAPH_H = 260;
  const WORKING_SCALE = 0.8;
  const SOLVED_ALPHA = 0.62;
  const READ_INK = 0.04;
  const EQUATION_STEP = 1.25;
  const GRAPH_SPAN = 20;
  const GRIP_PX = 12;
  const MIN_PICTURE_PX = 16;
  const IMAGE_URL = /^data:image\/(png|jpeg|webp|gif);base64,[A-Za-z0-9+/=]+$/;
  const MAX_UNDO = 200;
  const MIN_ZOOM = 0.1, MAX_ZOOM = 8;
  const DOT_SPACING = 100;
  const DOT_RADIUS = 3.5;
  const DOT_MIN_SPACING = 6;
  const OUTLINE_SCREEN_PX = 0.05;
  const OUTLINE_LEVELS = 5;
  const SAVE_DELAY = 400;
  const SAVE_MAX_WAIT = 5000;
  const VIEW_SAVE_DELAY = 1500;
  const PENS_KEY = 'wb.pens.v1';
  const BUTTON_BITS = [1, 4, 2];

  const prefs = {
    get(key, fallback) {
      try { const v = localStorage.getItem(key); return v ? JSON.parse(v) : fallback; } catch { return fallback; }
    },
    set(key, value) {
      try { localStorage.setItem(key, JSON.stringify(value)); return true; } catch { return false; }
    },
  };

  const MATHS_KEY = 'wb.maths';
  const MATHS_OPTIONS = [
    ['answer', 'Answer questions ending in =', '12 × 7 =, ∫ x² dx ='],
    ['value', 'Work out expressions without =', 'f(3), 2 + 3'],
    ['solve', 'Solve equations and systems', 'x² − 5x + 6 = 0; x + y = 3 and x − y = 1 looped together'],
    ['working', 'Show the working', 'linear and quadratic equations, step by step'],
    ['steps', 'Check worked steps', 'lines looped together: 2x + 3 = 11, 2x = 8, x = 4'],
    ['graph', 'Graph curves', 'y = sin x, x² + y² = 4'],
    ['variables', 'Use values and functions set on the board', 'a = 3, f(x) = 3x'],
  ];
  const mathsPrefs = Object.fromEntries(MATHS_OPTIONS.map(([key]) => [key, true]));
  for (const [key, on] of Object.entries(prefs.get(MATHS_KEY, {}) || {})) if (key in mathsPrefs && typeof on === 'boolean') mathsPrefs[key] = on;

  const DEFAULT_SWATCHES = { ink: INK_COLORS.filter(([v]) => v !== INVERT).map(([v]) => v), highlight: HIGHLIGHT_COLORS.map(([v]) => v) };
  const COLOR_NAMES = new Map([...INK_COLORS, ...HIGHLIGHT_COLORS].map(([v, name]) => [v, name]));
  const swatches = { ink: [...DEFAULT_SWATCHES.ink], highlight: [...DEFAULT_SWATCHES.highlight] };
  {
    const saved = prefs.get(COLORS_KEY, null);
    for (const kind of ['ink', 'highlight']) {
      const list = Array.isArray(saved?.[kind]) ? [...new Set(saved[kind].filter((c) => typeof c === 'string' && HEX.test(c)))] : null;
      if (list?.length) swatches[kind] = list.slice(0, MAX_SWATCHES);
    }
  }
  const saveSwatches = () => prefs.set(COLORS_KEY, swatches);
  const swatchKind = (pen) => (pen.kind === 'highlighter' ? 'highlight' : 'ink');

  let noteColor = prefs.get(NOTE_COLOR_KEY, NOTE_COLOR);
  if (!NOTE_COLORS.some(([c]) => c === noteColor)) noteColor = NOTE_COLOR;

  function copyFields(target, source) {
    if (!source) return;
    for (const k of PEN_FIELDS) if (typeof source[k] === typeof target[k]) target[k] = source[k];
  }

  const savedPens = prefs.get(PENS_KEY, null);
  const pens = PEN_DEFAULTS.map((d) => ({ ...d }));
  if (savedPens && Array.isArray(savedPens.pens)) {
    for (const p of savedPens.pens) copyFields(pens.find((x) => x.id === p?.id) || {}, p);
  } else {
    copyFields(pens[0], prefs.get('wb.settings.v2', null));
  }
  const penById = (id) => pens.find((p) => p.id === id) || pens[0];
  const ERASER = { id: 'eraser', name: 'Eraser', kind: 'eraser', key: 'E' };
  const NEATEN = { id: 'neaten', name: 'Neaten handwriting', kind: 'neaten', key: 'N' };
  const SHOWN_PENS = [['marker', 'D'], ['nib', 'F'], ['highlighter', 'G']].map(([id, key]) => {
    const pen = pens.find((p) => p.id === id);
    Object.defineProperty(pen, 'key', { value: key });
    return pen;
  });
  const NOTE = { id: 'note', name: 'Sticky note: click, or drag out its size', kind: 'note', key: 'T' };
  const MATHS = { id: 'maths', name: 'Maths: loop round handwritten maths to typeset it', kind: 'maths', key: 'M' };
  const TOOLS = [ERASER, NEATEN, MATHS, NOTE];
  const toolById = (id) => TOOLS.find((t) => t.id === id) || penById(id);
  const isPen = (tool) => !TOOLS.includes(tool);
  let activeTool = toolById(savedPens?.active);
  if (activeTool.retired) activeTool = SHOWN_PENS[0];
  let lastPen = isPen(activeTool) ? activeTool : pens[0];
  let showStringOn = savedPens?.showString ?? prefs.get('wb.settings.v2', {})?.showString ?? true;
  const penVersion = Object.fromEntries(pens.map((p) => [p.id, 0]));

  function savePens() {
    prefs.set(PENS_KEY, { active: activeTool.id, showString: showStringOn, pens });
  }

  const BOX_KINDS = new Set(['image', 'note', 'equation', 'graph']);
  const isBox = (st) => BOX_KINDS.has(st.kind);
  const isMark = (st) => st.kind === 'ink' || st.kind === 'shape';
  const inLayerOrder = (list) => [...list.filter((st) => st.kind === 'note'), ...list.filter((st) => st.kind !== 'note')];
  const objectId = () => Math.random().toString(36).slice(2, 10);
  const ID_RE = /^[a-z0-9]{1,24}$/;
  const SHAPE_NAMES = new Set(['line', 'arrow', 'circle', 'ellipse', 'rectangle', 'triangle', 'polygon']);
  const stripCache = ({ _path, _paths, _smooth, _bounds, _fill, _v, _img, _imgColor, _failed, ...rest }) => rest;

  const polylines = (st) => (st.kind === 'shape'
    ? st.paths.map((p) => (p.closed ? [...p.pts, p.pts[0]] : p.pts))
    : [st.pts]);

  function boundsOf(st) {
    if (!st._bounds && isBox(st)) {
      st._bounds = { minX: st.x, minY: st.y, maxX: st.x + st.w, maxY: st.y + st.h };
    } else if (!st._bounds) {
      let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
      for (const line of polylines(st)) for (const p of line) {
        minX = Math.min(minX, p.x); minY = Math.min(minY, p.y); maxX = Math.max(maxX, p.x); maxY = Math.max(maxY, p.y);
      }
      const pad = st.size / 2 + 2;
      st._bounds = { minX: (minX - pad) / st.z, minY: (minY - pad) / st.z, maxX: (maxX + pad) / st.z, maxY: (maxY + pad) / st.z };
    }
    return st._bounds;
  }
  const within = (inner, outer) => inner.minX >= outer.minX && inner.maxX <= outer.maxX && inner.minY >= outer.minY && inner.maxY <= outer.maxY;

  function shapePath(paths) {
    const path = new Path2D();
    for (const { closed, pts } of paths) {
      pts.forEach((p, i) => (i ? path.lineTo(p.x, p.y) : path.moveTo(p.x, p.y)));
      if (closed) path.closePath();
    }
    return path;
  }

  function toWorld(path, z) {
    const out = new Path2D();
    out.addPath(path, new DOMMatrix([1 / z, 0, 0, 1 / z, 0, 0]));
    return out;
  }

  const penLook = (pen, z) => ({ ...pen, taperStart: pen.taperStart * z, taperEnd: pen.taperEnd * z });
  const nibShape = (st) => st.kind === 'shape' && st.hl && penById(st.pen).nibAngle !== undefined;

  function geometryOf(st, zoom = null) {
    if (st.kind === 'shape') {
      const v = penVersion[st.pen] ?? 0;
      if (!st._path || (nibShape(st) && st._v !== v)) {
        st._path = toWorld(nibShape(st) ? Ink.nibPath(st.paths, st.size, penById(st.pen)) : shapePath(st.paths), st.z);
        st._v = v;
      }
      return st._path;
    }
    const v = penVersion[st.pen] ?? 0, look = penLook(penById(st.pen), st.z);
    if (st._v !== v || !st._smooth) {
      st._smooth = Ink.points(st.pts, look);
      st._paths = [];
      st._v = v;
    }
    const level = zoom ? Math.max(0, Math.min(OUTLINE_LEVELS, Math.floor(Math.log2((OUTLINE_SCREEN_PX * st.z) / (zoom * Ink.OUTLINE_TOLERANCE))))) : 0;
    if (!st._paths[level]) {
      const path = st._smooth ? Ink.outline(st._smooth, st.size, look, 0, st._smooth.length, Ink.OUTLINE_TOLERANCE * 2 ** level) : null;
      st._paths[level] = path && toWorld(path, st.z);
    }
    return st._paths[level];
  }

  const closedPathOf = (paths) => shapePath(paths.filter((p) => p.closed));
  function fillGeometryOf(st) {
    if (!st._fill) st._fill = toWorld(closedPathOf(st.paths), st.z);
    return st._fill;
  }

  let negativeOn = false;
  const flipped = new Map();
  function inkColor(color) {
    if (color === INVERT) return '#ffffff';
    if (!negativeOn) return color;
    if (!flipped.has(color)) flipped.set(color, flipBlackWhite(color));
    return flipped.get(color);
  }
  function flipBlackWhite(color) {
    const m = /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(color);
    if (!m) return color;
    const hex = m[1].length === 3 ? [...m[1]].map((c) => c + c).join('') : m[1];
    const [r, g, b] = [0, 2, 4].map((i) => parseInt(hex.slice(i, i + 2), 16));
    const neutral = Math.max(r, g, b) - Math.min(r, g, b) <= 40;
    const light = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255;
    if (!neutral || (light > 0.22 && light < 0.78)) return color;
    return `#${[r, g, b].map((v) => (255 - v).toString(16).padStart(2, '0')).join('')}`;
  }

  let noteBoxes = [];
  const collectNotes = () => { noteBoxes = strokes.filter((st) => st.kind === 'note').map(boundsOf); };
  const onNote = (b) => noteBoxes.some((n) => within(b, n));
  const markColor = (st) => (st.shown ? st.color : negativeOn && st.color !== INVERT && onNote(boundsOf(st)) ? st.color : inkColor(st.color));
  function liveColor(g, st, pts) {
    const start = pts[0] && screenToWorld(pts[0].x + g.off.x, pts[0].y + g.off.y);
    return negativeOn && st.color !== INVERT && start && onNote({ minX: start.x, maxX: start.x, minY: start.y, maxY: start.y })
      ? st.color : inkColor(st.color);
  }

  const swatchFill = (color) => (color === INVERT ? 'linear-gradient(90deg, #f4f4f4 50%, #111 50%)' : inkColor(color));

  function paint(ctx, st, path, lineWidth, fill = st.fill ? fillGeometryOf(st) : null) {
    if (!path) return;
    const alpha = st.hl && !flatHighlight.has(ctx) ? HIGHLIGHT_ALPHA : 1;
    ctx.globalAlpha = alpha;
    if (st.kind === 'shape') {
      if (fill) {
        ctx.globalAlpha = alpha * FILL_ALPHA;
        ctx.fillStyle = markColor(st);
        ctx.fill(fill);
        ctx.globalAlpha = alpha;
      }
      if (nibShape(st)) {
        ctx.fillStyle = markColor(st);
        ctx.fill(path);
        ctx.globalAlpha = 1;
        return;
      }
      ctx.lineWidth = lineWidth;
      ctx.lineJoin = 'round';
      ctx.lineCap = 'round';
      ctx.strokeStyle = markColor(st);
      ctx.stroke(path);
    } else {
      ctx.fillStyle = markColor(st);
      ctx.fill(path);
    }
    ctx.globalAlpha = 1;
  }

  function imageOf(st) {
    if (!st._img) {
      st._img = new Image();
      st._img.onload = requestRender;
      st._img.src = st.src;
    }
    return st._img;
  }

  function paintImage(ctx, st) {
    const img = imageOf(st);
    if (!img.complete || !img.naturalWidth) return;
    ctx.imageSmoothingQuality = 'high';
    ctx.drawImage(img, st.x, st.y, st.w, st.h);
  }

  const HEX_COLOR = /^#[0-9a-fA-F]{3,8}$/;
  function equationImage(st) {
    const color = HEX_COLOR.test(markColor(st)) ? markColor(st) : '#000000';
    if (st._img && st._imgColor === color) return st._img;
    const img = new Image();
    st._img = img;
    st._imgColor = color;
    Maths.typeset(st.tex).then(({ markup }) => {
      img.onload = requestRender;
      img.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(markup.replace('<svg', `<svg color="${color}"`))}`;
    }, () => { st._failed = true; requestRender(); });
    return img;
  }

  function paintEquation(ctx, st) {
    const img = equationImage(st);
    if (img.complete && img.naturalWidth) {
      const worked = st.solved && !/^\\(checkmark|times)$/.test(st.tex);
      if (worked) { ctx.save(); ctx.globalAlpha = SOLVED_ALPHA; }
      ctx.drawImage(img, st.x, st.y, st.w, st.h);
      if (worked) ctx.restore();
    } else if (st._failed) {
      ctx.save();
      ctx.fillStyle = st._imgColor;
      ctx.font = `${Math.min(st.h, 24)}px ui-monospace, monospace`;
      ctx.textBaseline = 'middle';
      ctx.fillText(st.tex, st.x, st.y + st.h / 2, st.w);
      ctx.restore();
    }
  }

  let varsKey = null, varsCache = {};
  const definitionTexs = (except) => strokes
    .filter((o) => o.kind === 'equation' && !o.solved && !o.ask && !(Array.isArray(except) ? except.includes(o) : o === except)).map((o) => o.tex);
  function boardVariables(except = null) {
    if (!Algebra.ready() || !mathsPrefs.variables) return {};
    const texs = definitionTexs(except);
    if (except) return Algebra.variables(texs);
    const key = texs.join('\n');
    if (key !== varsKey) { varsKey = key; varsCache = Algebra.variables(texs); }
    return varsCache;
  }

  const plotCache = new Map();
  function plotOf(tex) {
    const vars = boardVariables(), key = `${tex}\n${JSON.stringify(vars)}`;
    if (!plotCache.has(key)) {
      if (plotCache.size > 100) plotCache.clear();
      plotCache.set(key, { plot: Algebra.plot(tex, vars), key, segments: new Map() });
    }
    return plotCache.get(key);
  }

  function niceStep(span) {
    const raw = span, p = 10 ** Math.floor(Math.log10(raw)), m = raw / p;
    return (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10) * p;
  }
  const label = (v) => String(Number(v.toPrecision(4))).replace('-', '−');

  function contour(F, x0, x1, y0, y1, nx, ny) {
    const vals = new Float64Array((nx + 1) * (ny + 1));
    for (let j = 0; j <= ny; j++) for (let i = 0; i <= nx; i++) vals[j * (nx + 1) + i] = F(x0 + ((x1 - x0) * i) / nx, y0 + ((y1 - y0) * j) / ny);
    const segs = [];
    for (let j = 0; j < ny; j++) {
      for (let i = 0; i < nx; i++) {
        const at = (a, b) => vals[(j + b) * (nx + 1) + i + a];
        const c = [[0, 0], [1, 0], [1, 1], [0, 1]], v = c.map(([a, b]) => at(a, b));
        if (!v.every(Number.isFinite)) continue;
        const pts = [];
        for (let e = 0; e < 4; e++) {
          const p = v[e], q = v[(e + 1) % 4];
          if ((p < 0) === (q < 0)) continue;
          const t = p / (p - q), [ax, ay] = c[e], [bx, by] = c[(e + 1) % 4];
          pts.push([x0 + ((x1 - x0) * (i + ax + (bx - ax) * t)) / nx, y0 + ((y1 - y0) * (j + ay + (by - ay) * t)) / ny]);
        }
        if (pts.length >= 2) segs.push(pts[0], pts[1]);
        if (pts.length === 4) segs.push(pts[2], pts[3]);
      }
    }
    return segs;
  }

  function paintGraph(ctx, st) {
    const { x, y, w, h } = st, { cx, cy, sx } = st.view, sy = (sx * h) / w;
    const left = cx - sx / 2, top = cy + sy / 2;
    const X = (gx) => x + ((gx - left) * w) / sx, Y = (gy) => y + ((top - gy) * h) / sy;
    const unit = Math.max(w, h) / 360;
    const dark = isNegative();
    ctx.save();
    ctx.beginPath();
    ctx.roundRect(x, y, w, h, Math.min(8 * unit, w / 10, h / 10));
    ctx.fillStyle = dark ? '#1c1e22' : '#ffffff';
    ctx.fill();
    ctx.lineWidth = unit;
    ctx.strokeStyle = dark ? 'rgba(255, 255, 255, 0.16)' : 'rgba(0, 0, 0, 0.16)';
    ctx.stroke();
    ctx.clip();
    const step = niceStep(sx / 8);
    ctx.strokeStyle = dark ? 'rgba(255, 255, 255, 0.07)' : 'rgba(0, 0, 0, 0.07)';
    ctx.beginPath();
    for (let gx = Math.ceil(left / step) * step; gx <= left + sx; gx += step) { ctx.moveTo(X(gx), y); ctx.lineTo(X(gx), y + h); }
    for (let gy = Math.ceil((top - sy) / step) * step; gy <= top; gy += step) { ctx.moveTo(x, Y(gy)); ctx.lineTo(x + w, Y(gy)); }
    ctx.stroke();
    const ax = Math.min(x + w - 4 * unit, Math.max(x + 4 * unit, X(0))), ay = Math.min(y + h - 4 * unit, Math.max(y + 4 * unit, Y(0)));
    ctx.strokeStyle = dark ? 'rgba(255, 255, 255, 0.5)' : 'rgba(0, 0, 0, 0.5)';
    ctx.lineWidth = 1.25 * unit;
    ctx.beginPath();
    ctx.moveTo(ax, y); ctx.lineTo(ax, y + h);
    ctx.moveTo(x, ay); ctx.lineTo(x + w, ay);
    ctx.stroke();
    ctx.fillStyle = dark ? 'rgba(255, 255, 255, 0.6)' : 'rgba(0, 0, 0, 0.55)';
    ctx.font = `${11 * unit}px system-ui, sans-serif`;
    ctx.textAlign = 'center';
    ctx.textBaseline = ay > y + h - 20 * unit ? 'bottom' : 'top';
    for (let gx = Math.ceil(left / step) * step; gx <= left + sx; gx += step) {
      if (Math.abs(gx) > step / 2 && Math.abs(X(gx) - x) > 12 * unit && Math.abs(x + w - X(gx)) > 12 * unit) ctx.fillText(label(gx), X(gx), ay + (ctx.textBaseline === 'top' ? 3 : -3) * unit);
    }
    ctx.textAlign = ax > x + w - 30 * unit ? 'right' : 'left';
    ctx.textBaseline = 'middle';
    for (let gy = Math.ceil((top - sy) / step) * step; gy <= top; gy += step) {
      if (Math.abs(gy) > step / 2 && Y(gy) - y > 8 * unit && y + h - Y(gy) > 8 * unit) ctx.fillText(label(gy), ax + (ctx.textAlign === 'left' ? 4 : -4) * unit, Y(gy));
    }
    if (!Algebra.ready()) {
      Algebra.load().then(requestRender, () => {});
    } else {
      const texs = st.tex.split('\n'), entries = texs.map(plotOf);
      const own = HEX_COLOR.test(inkColor(st.color)) ? inkColor(st.color) : '#000000';
      const colorOf = (k) => (k === 0 ? own : GRAPH_COLORS[(k - 1) % GRAPH_COLORS.length]);
      ctx.lineWidth = 2.25 * unit;
      ctx.lineJoin = ctx.lineCap = 'round';
      entries.forEach((entry, k) => {
        const plot = entry.plot;
        ctx.strokeStyle = colorOf(k);
        ctx.beginPath();
        if (plot?.kind === 'y') {
          const n = 600;
          let down = false, prev = 0;
          for (let j = 0; j <= n; j++) {
            const gx = left + (sx * j) / n, gy = plot.f(gx);
            if (!Number.isFinite(gy)) { down = false; continue; }
            if (down && Math.abs(gy - prev) > sy * 1.5) down = false;
            if (down) ctx.lineTo(X(gx), Y(gy)); else ctx.moveTo(X(gx), Y(gy));
            down = true;
            prev = gy;
          }
        } else if (plot?.kind === 'implicit') {
          const ny = 120, nx = Math.max(40, Math.round((ny * w) / h));
          const key = `${left},${top},${sx},${sy},${nx},${ny}`;
          if (!entry.segments.has(key)) entry.segments.set(key, contour(plot.F, left, left + sx, top - sy, top, nx, ny));
          const segs = entry.segments.get(key);
          for (let j = 0; j < segs.length; j += 2) { ctx.moveTo(X(segs[j][0]), Y(segs[j][1])); ctx.lineTo(X(segs[j + 1][0]), Y(segs[j + 1][1])); }
        }
        ctx.stroke();
      });
      if (!entries.some((e) => e.plot)) {
        ctx.fillStyle = own;
        ctx.font = `${14 * unit}px system-ui, sans-serif`;
        ctx.textAlign = 'center';
        ctx.textBaseline = 'top';
        ctx.fillText("Can't graph this. Is every letter but x and y set?", x + w / 2, y + 10 * unit, w - 16 * unit);
      }
      const key = `${st.tex}\n${JSON.stringify(boardVariables())}\n${left},${sx},${sy},${cy}`;
      if (!graphPoints.has(key)) {
        if (graphPoints.size > 100) graphPoints.clear();
        const plots = entries.map((e) => e.plot);
        graphPoints.set(key, plots.length === 1
          ? (plots[0]?.kind === 'y' ? keyPoints(plots[0].f, left, left + sx, top - sy, top) : [])
          : meetingPoints(plots, left, left + sx, top - sy, top));
      }
      drawPointLabels(ctx, graphPoints.get(key), entries.length === 1 ? own : (dark ? '#ecebe8' : '#24262b'), { x, y, w, h, unit, dark, X, Y });
    }
    ctx.restore();
  }

  const GRAPH_COLORS = ['#d1361d', '#178a3c', '#8e44ad'];
  const graphPoints = new Map();

  function drawPointLabels(ctx, pts, color, { x, y, w, h, unit, dark, X, Y }) {
    ctx.fillStyle = color;
    ctx.font = `${10.5 * unit}px system-ui, sans-serif`;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'alphabetic';
    const taken = [];
    for (const p of pts) {
      const px = X(p.x), py = Y(p.y);
      ctx.beginPath();
      ctx.arc(px, py, 3 * unit, 0, Math.PI * 2);
      ctx.fill();
      const text = `(${label(p.x)}, ${label(p.y)})`, tw = ctx.measureText(text).width, th = 10.5 * unit;
      for (const [dx, dy] of [[5, -5], [-5 - tw / unit, -5], [5, 5 + 10.5], [-5 - tw / unit, 5 + 10.5]]) {
        const bx = px + dx * unit, by = py + dy * unit;
        const box = { x0: bx, x1: bx + tw, y0: by - th, y1: by + 2 * unit };
        if (box.x0 < x + 2 * unit || box.x1 > x + w - 2 * unit || box.y0 < y + 2 * unit || box.y1 > y + h - 2 * unit) continue;
        if (taken.some((t) => t.x0 < box.x1 && t.x1 > box.x0 && t.y0 < box.y1 && t.y1 > box.y0)) continue;
        taken.push(box);
        ctx.save();
        ctx.strokeStyle = dark ? '#1c1e22' : '#ffffff';
        ctx.lineWidth = 3 * unit;
        ctx.lineJoin = 'round';
        ctx.strokeText(text, bx, by);
        ctx.restore();
        ctx.fillText(text, bx, by);
        break;
      }
    }
  }

  function meetingPoints(plots, x0, x1, y0, y1) {
    const out = [];
    const n = 2000, h = (x1 - x0) / n;
    const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : NaN);
    const scan = (g, yOf) => {
      for (let k = 0; k < n; k++) {
        let a = x0 + k * h, b = a + h, ga = num(g(a)), gb = num(g(b));
        if (!Number.isFinite(ga) || !Number.isFinite(gb) || ga * gb > 0) continue;
        for (let it = 0; it < 60; it++) { const m = (a + b) / 2, gm = num(g(m)); if (ga * gm <= 0) b = m; else { a = m; ga = gm; } }
        const px = (a + b) / 2, py = num(yOf(px));
        if (!Number.isFinite(py) || py < y0 || py > y1 || Math.abs(num(g(px))) > 1e-6 * Math.max(1, Math.abs(py))) continue;
        const round = (v) => { const r = Math.abs(v - Math.round(v)) < 1e-6 ? Math.round(v) : Math.round(v * 100) / 100; return Object.is(r, -0) ? 0 : r; };
        const p = { x: round(px), y: round(py) };
        if (!out.some((q) => Math.abs(q.x - p.x) < 1e-3 && Math.abs(q.y - p.y) < 1e-3)) out.push(p);
      }
    };
    for (let i = 0; i < plots.length; i++) for (let j = i + 1; j < plots.length; j++) {
      const [p, q] = [plots[i], plots[j]];
      if (!p || !q) continue;
      if (p.kind === 'y' && q.kind === 'y') scan((t) => p.f(t) - q.f(t), p.f);
      else if (p.kind === 'y' || q.kind === 'y') {
        const [c, imp] = p.kind === 'y' ? [p, q] : [q, p];
        scan((t) => imp.F(t, c.f(t)), c.f);
      }
    }
    return out.sort((p, q) => p.x - q.x).slice(0, 6);
  }

  function keyPoints(f, x0, x1, y0, y1) {
    const val = (t) => { const v = f(t); return typeof v === 'number' && Number.isFinite(v) ? v : NaN; };
    const n = 1200, h = (x1 - x0) / n, out = [];
    const add = (px) => {
      const py = val(px);
      if (!Number.isFinite(py) || py < y0 || py > y1) return;
      const round = (v) => (Math.abs(v - Math.round(v)) < 1e-6 ? Math.round(v) : Math.round(v * 100) / 100);
      const p = { x: round(px), y: round(py) };
      if (Object.is(p.x, -0)) p.x = 0;
      if (Object.is(p.y, -0)) p.y = 0;
      if (!out.some((q) => Math.abs(q.x - p.x) < (x1 - x0) / 60)) out.push(p);
    };
    const bisect = (a, b, g) => { let ga = g(a); for (let k = 0; k < 60; k++) { const m = (a + b) / 2, gm = g(m); if (ga * gm <= 0) b = m; else { a = m; ga = gm; } } return (a + b) / 2; };
    if (x0 < 0 && x1 > 0) add(0);
    const slope = (t) => (val(t + h / 4) - val(t - h / 4)) / (h / 2);
    for (let k = 0; k < n; k++) {
      const a = x0 + k * h, b = a + h, fa = val(a), fb = val(b);
      if (!Number.isFinite(fa) || !Number.isFinite(fb)) continue;
      if (fa === 0) add(a);
      else if (fa * fb < 0 && Math.abs(fa - fb) < (y1 - y0)) add(bisect(a, b, val));
      const sa = slope(a), sb = slope(b);
      if (Number.isFinite(sa) && Number.isFinite(sb) && sa * sb < 0 && Math.abs(fa - fb) < (y1 - y0) / 4) add(bisect(a, b, slope));
    }
    const mid = (x0 + x1) / 2;
    return out.sort((p, q) => Math.abs(p.x - mid) - Math.abs(q.x - mid)).slice(0, 5).sort((p, q) => p.x - q.x);
  }

  function paintNote(ctx, st) {
    const r = Math.min(6, st.w / 12, st.h / 12);
    ctx.save();
    ctx.shadowColor = 'rgba(0, 0, 0, 0.18)';
    ctx.shadowBlur = 10 * ctx.getTransform().a;
    ctx.shadowOffsetY = 3 * ctx.getTransform().a;
    ctx.beginPath();
    ctx.roundRect(st.x, st.y, st.w, st.h, r);
    ctx.fillStyle = st.color;
    ctx.fill();
    ctx.restore();
  }

  const r1 = (n) => Math.round(n * 10) / 10;
  function serialize(st) {
    const id = st.id ? { id: st.id } : {};
    if (st.kind === 'image') return { k: 'm', ...id, x: r1(st.x), y: r1(st.y), w: r1(st.w), h: r1(st.h), src: st.src };
    if (st.kind === 'note') return { k: 'n', ...id, x: r1(st.x), y: r1(st.y), w: r1(st.w), h: r1(st.h), c: st.color };
    if (st.kind === 'equation') {
      const o = { k: 'e', ...id, x: r1(st.x), y: r1(st.y), w: r1(st.w), h: r1(st.h), c: st.color, t: st.tex };
      if (st.ask) o.a = st.ask;
      if (st.solved) o.s = 1;
      return o;
    }
    if (st.kind === 'graph') {
      const o = { k: 'g', ...id, x: r1(st.x), y: r1(st.y), w: r1(st.w), h: r1(st.h), c: st.color, t: st.tex, v: [st.view.cx, st.view.cy, st.view.sx] };
      if (st.of) o.o = st.of;
      return o;
    }
    const o = { k: st.kind === 'shape' ? 's' : 'i', c: st.color, w: st.size, pen: st.pen, z: st.z, h: st.hl ? 1 : 0 };
    if (st.kind === 'shape') {
      if (st.fill) o.f = 1;
      if (st.name) o.n = st.name;
      if (st.id) o.id = st.id;
      if (st.link) o.l = [st.link.a || '', st.link.b || ''];
      o.g = st.paths.map((p) => ({ c: p.closed ? 1 : 0, p: p.pts.flatMap((q) => [r1(q.x), r1(q.y)]) }));
    } else {
      o.p = st.pts.flatMap((q) => [r1(q.x), r1(q.y), Math.round(q.v * 1000) / 1000]);
    }
    return o;
  }

  const savedForms = new WeakMap();
  function savedForm(st) {
    let o = savedForms.get(st);
    if (!o) savedForms.set(st, (o = serialize(st)));
    return o;
  }

  const finite = (n) => typeof n === 'number' && Number.isFinite(n);
  const idOf = (o) => (typeof o.id === 'string' && ID_RE.test(o.id) ? { id: o.id } : {});
  function deserialize(o) {
    if (o?.k === 'm') {
      if (typeof o.src !== 'string' || o.src.length > MAX_IMAGE_CHARS || !IMAGE_URL.test(o.src)) return null;
      if (![o.x, o.y, o.w, o.h].every(finite) || o.w <= 0 || o.h <= 0) return null;
      return { kind: 'image', ...idOf(o), x: o.x, y: o.y, w: o.w, h: o.h, src: o.src };
    }
    if (o?.k === 'n') {
      if (![o.x, o.y, o.w, o.h].every(finite) || o.w <= 0 || o.h <= 0) return null;
      return { kind: 'note', ...idOf(o), x: o.x, y: o.y, w: o.w, h: o.h, color: typeof o.c === 'string' && o.c.length <= 32 ? o.c : NOTE_COLOR };
    }
    if (o?.k === 'e') {
      if (![o.x, o.y, o.w, o.h].every(finite) || o.w <= 0 || o.h <= 0) return null;
      if (typeof o.t !== 'string' || !o.t || o.t.length > MAX_TEX_CHARS) return null;
      const color = typeof o.c === 'string' && o.c.length <= 32 ? o.c : '#000000';
      const eq = { kind: 'equation', ...idOf(o), x: o.x, y: o.y, w: o.w, h: o.h, tex: o.t, color };
      if (typeof o.a === 'string' && o.a && o.a.length <= MAX_TEX_CHARS) eq.ask = o.a;
      if (o.s === 1) eq.solved = true;
      return eq;
    }
    if (o?.k === 'g') {
      if (![o.x, o.y, o.w, o.h].every(finite) || o.w <= 0 || o.h <= 0) return null;
      if (typeof o.t !== 'string' || !o.t || o.t.length > MAX_TEX_CHARS) return null;
      if (!Array.isArray(o.v) || o.v.length !== 3 || !o.v.every(finite) || o.v[2] <= 0) return null;
      const color = typeof o.c === 'string' && o.c.length <= 32 ? o.c : '#000000';
      const graph = { kind: 'graph', ...idOf(o), x: o.x, y: o.y, w: o.w, h: o.h, tex: o.t, color, view: { cx: o.v[0], cy: o.v[1], sx: o.v[2] } };
      if (typeof o.o === 'string' && ID_RE.test(o.o)) graph.of = o.o;
      return graph;
    }
    if (!o || typeof o !== 'object' || typeof o.c !== 'string' || o.c.length > 32) return null;
    if (!finite(o.w) || o.w <= 0 || o.w > 5000 || !finite(o.z) || o.z < 0.01 || o.z > 100) return null;
    const base = { pen: penById(o.pen).id, color: o.c, size: o.w, z: o.z, hl: o.h === 1 };
    if (o.k === 's') {
      if (!Array.isArray(o.g) || !o.g.length) return null;
      const paths = [];
      for (const g of o.g) {
        if (!g || !Array.isArray(g.p) || g.p.length < 4 || !g.p.every(finite)) return null;
        const pts = [];
        for (let i = 0; i + 1 < g.p.length; i += 2) pts.push({ x: g.p[i], y: g.p[i + 1] });
        paths.push({ closed: g.c === 1, pts });
      }
      const shape = { kind: 'shape', ...base, fill: o.f === 1 && paths.some((p) => p.closed), paths, ...idOf(o) };
      if (SHAPE_NAMES.has(o.n)) shape.name = o.n;
      if (Array.isArray(o.l) && o.l.length === 2) {
        const end = (v) => (typeof v === 'string' && ID_RE.test(v) ? v : null);
        shape.link = { a: end(o.l[0]), b: end(o.l[1]) };
      }
      return shape;
    }
    if (o.k !== 'i' || !Array.isArray(o.p) || o.p.length < 3 || !o.p.every(finite)) return null;
    const pts = [];
    for (let i = 0; i + 2 < o.p.length; i += 3) pts.push({ x: o.p[i], y: o.p[i + 1], v: o.p[i + 2] });
    return { kind: 'ink', ...base, pts };
  }

  function fromOldFormat(o) {
    if (!o || typeof o.c !== 'string' || !finite(o.s) || o.s <= 0 || !Array.isArray(o.p) || o.p.length < 3) return null;
    if (!o.p.every(finite)) return null;
    const pts = [];
    for (let i = 0; i + 2 < o.p.length; i += 3) pts.push({ x: o.p[i], y: o.p[i + 1], v: o.p[i + 2] });
    return { kind: 'ink', pen: penById(o.k).id, color: o.c, size: o.s, z: 1, hl: false, pts };
  }

  let store = null;
  let boards = [];
  let board = null;
  let boardReady = false;
  let loadToken = 0;
  let strokes = [];
  let undoStack = [];
  let redoStack = [];
  const view = { x: 0, y: 0, z: 1 };

  function renderUndoButtons() {
    $('undo').disabled = !undoStack.length;
    $('redo').disabled = !redoStack.length;
  }

  function commit(next, snapshot = strokes) {
    undoStack.push(snapshot);
    if (undoStack.length > MAX_UNDO) undoStack.shift();
    redoStack = [];
    strokes = next;
    markDirty();
    renderUndoButtons();
  }

  function undo() {
    if (!boardReady || !undoStack.length) return;
    redoStack.push(strokes);
    strokes = undoStack.pop();
    requestRender();
    markDirty();
    renderUndoButtons();
    Sounds.play('undo');
  }

  function redo() {
    if (!boardReady || !redoStack.length) return;
    undoStack.push(strokes);
    strokes = redoStack.pop();
    requestRender();
    markDirty();
    renderUndoButtons();
    Sounds.play('redo');
  }

  function why(err) {
    console.error(err);
    const reasons = {
      QuotaExceededError: " because the browser's storage is full",
      InvalidStateError: " because the browser's storage isn't available right now",
      UnknownError: " because the browser's storage isn't available right now",
      NotFoundError: " because it couldn't be found",
      SyntaxError: " because the file isn't a Mathboard backup",
      DataCloneError: " because the drawing couldn't be stored",
    };
    return reasons[err?.name] || '';
  }

  let saveTimer = null;
  let strokesDirty = false;
  let viewDirty = false;
  let saveFailed = false;
  let saving = Promise.resolve();

  function markDirty() {
    if (!boardReady) return;
    strokesDirty = true;
    scheduleSave(SAVE_DELAY);
  }

  function markViewDirty() {
    if (!boardReady) return;
    viewDirty = true;
    if (!strokesDirty) scheduleSave(VIEW_SAVE_DELAY);
  }

  let saveWaitingSince = 0;
  function scheduleSave(ms) {
    clearTimeout(saveTimer);
    saveTimer = setTimeout(() => {
      if (gesture && performance.now() - (saveWaitingSince ||= performance.now()) < SAVE_MAX_WAIT) scheduleSave(SAVE_DELAY);
      else flushSave();
    }, ms);
  }

  function flushSave() {
    clearTimeout(saveTimer);
    saveTimer = null;
    saveWaitingSince = 0;
    if (!boardReady || (!strokesDirty && !viewDirty)) return saving;
    const meta = board, withStrokes = strokesDirty;
    meta.view = { x: view.x, y: view.y, z: view.z };
    if (withStrokes) meta.updated = Date.now();
    const data = withStrokes ? strokes.map(savedForm) : null;
    strokesDirty = viewDirty = false;
    saving = saving.then(() => store.save({ ...meta }, data)).then(
      () => {
        if (saveFailed) { saveFailed = false; if (statusEl.textContent.startsWith("Couldn't save")) setStatus(''); }
        if (withStrokes) renderBoardList();
      },
      (err) => {
        saveFailed = true;
        if (board === meta) { strokesDirty ||= withStrokes; viewDirty = true; }
        setStatus(`Couldn't save this board${why(err)}. Export a backup from the boards panel to be safe.`);
      });
    return saving;
  }

  window.addEventListener('pagehide', flushSave);
  document.addEventListener('visibilitychange', () => { if (document.hidden) flushSave(); else refreshFromStore(); });
  window.addEventListener('focus', refreshFromStore);
  window.addEventListener('beforeunload', (e) => { if (saveFailed) e.preventDefault(); });

  let refreshing = false;
  async function refreshFromStore() {
    if (!store || !board || !boardReady || refreshing) return;
    refreshing = true;
    try {
      await saving;
      const list = await store.list();
      if (!boardReady || gesture || strokesDirty || viewDirty || saveTimer) return;
      const fresh = list.find((b) => b.id === board.id);
      const newer = fresh && (fresh.updated || 0) > (board.updated || 0);
      boards = list;
      if (!fresh) {
        const next = boards.length ? mostRecent() : await createBoard('Board');
        await openBoard(next.id);
        notify('This board was deleted in another tab.');
      } else if (newer) {
        const keep = { x: view.x, y: view.y, z: view.z };
        await openBoard(fresh.id);
        Object.assign(view, keep);
        requestRender();
        notify('Updated with changes made in another tab.');
      } else {
        board = fresh;
        renderBoardTitle();
        renderBoardList();
        renderBackground();
      }
    } catch {} finally {
      refreshing = false;
    }
  }

  const newId = () => `b${Date.now().toString(36)}${Math.random().toString(36).slice(2, 8)}`;
  const newMeta = (name) => ({
    id: newId(), name, created: Date.now(), updated: Date.now(), view: { x: 0, y: 0, z: 1 },
    ...(board?.paper ? { paper: { ...paperOf(board) } } : {}),
  });

  function paperOf(meta) {
    const p = meta?.paper;
    return {
      template: PAPER_TEMPLATES.some(([t]) => t === p?.template) ? p.template : DEFAULT_PAPER.template,
      color: typeof p?.color === 'string' && HEX.test(p.color) ? p.color : DEFAULT_PAPER.color,
    };
  }

  function uniqueName(base) {
    const names = new Set(boards.map((b) => b.name));
    if (!names.has(base)) return base;
    for (let i = 2; ; i++) if (!names.has(`${base} ${i}`)) return `${base} ${i}`;
  }

  async function createBoard(name, strokeData = []) {
    const meta = newMeta(uniqueName(name));
    await store.save(meta, strokeData);
    boards.push(meta);
    return meta;
  }

  function showHint() {
    const hint = document.getElementById('hint');
    hint.hidden = false;
    const hide = () => {
      hint.classList.add('gone');
      setTimeout(() => { hint.hidden = true; }, 400);
      removeEventListener('pointerdown', hide, true);
      removeEventListener('keydown', hide, true);
    };
    addEventListener('pointerdown', hide, true);
    addEventListener('keydown', hide, true);
  }

  async function offerReader() {
    if (!/^https?:$/.test(location.protocol) || prefs.get('wb.readerOffer', '') === 'later' || await Maths.saved()) return;
    const offer = $('reader-offer');
    offer.hidden = false;
    $('reader-later').onclick = () => { offer.hidden = true; prefs.set('wb.readerOffer', 'later'); };
    $('reader-get').onclick = async () => {
      offer.hidden = true;
      setStatus('Downloading the maths reader in the background…');
      try {
        await Maths.warm((done, total) => {
          setStatus(`Downloading the maths reader in the background: ${Math.round(done * 100)}% of ${Math.round(total / 1e6)} MB. Keep drawing.`);
        });
        notify('The maths reader is ready, offline too.');
      } catch (err) {
        setStatus(`Couldn't download the maths reader${mathsTrouble(err)}. It will try again when you use the maths tool.`);
      }
    };
  }

  async function createFirstBoard() {
    const old = prefs.get('wb.strokes', null);
    const migrated = prefs.get('wb.migrated', false);
    const oldStrokes = !migrated && Array.isArray(old) ? old.map(fromOldFormat).filter(Boolean) : [];
    const meta = await createBoard('My board', oldStrokes.map(serialize));
    if (oldStrokes.length) {
      const back = await store.load(meta.id);
      if (Array.isArray(back) && back.length === oldStrokes.length) prefs.set('wb.migrated', true);
      else setStatus('Your earlier drawing may not have copied over completely. It is still kept in the browser.');
    }
    return meta;
  }

  const sanitizeView = (v) => (v && finite(v.x) && finite(v.y) && finite(v.z) && v.z >= MIN_ZOOM && v.z <= MAX_ZOOM
    ? { x: v.x, y: v.y, z: v.z } : { x: 0, y: 0, z: 1 });

  async function openBoard(id) {
    endActive();
    await flushSave();
    const meta = boards.find((b) => b.id === id);
    if (!meta) return;
    const token = ++loadToken;
    boardReady = false;
    board = meta;
    strokes = [];
    undoStack = [];
    redoStack = [];
    renderUndoButtons();
    renderBoardTitle();
    renderBoardList();
    requestRender();
    let data;
    try {
      data = await store.load(id);
    } catch (err) {
      if (token === loadToken) setStatus(`Couldn't open "${meta.name}"${why(err)}. Nothing was changed.`);
      return;
    }
    if (token !== loadToken) return;
    strokes = (Array.isArray(data) ? data : []).map(deserialize).filter(Boolean);
    Object.assign(view, sanitizeView(meta.view));
    boardReady = true;
    prefs.set('wb.lastBoard', id);
    requestRender();
  }

  async function newBoard() {
    await flushSave();
    try {
      const meta = await createBoard('Board');
      await openBoard(meta.id);
      closeDrawer();
    } catch (err) {
      setStatus(`Couldn't create a board${why(err)}.`);
    }
  }

  async function renameBoard(meta, name) {
    name = name.trim().slice(0, 80);
    if (!name || name === meta.name) return;
    meta.name = name;
    renderBoardTitle();
    renderBoardList();
    if (meta === board) await flushSave();
    try { await store.save({ ...meta }, null); } catch (err) { setStatus(`Couldn't rename${why(err)}.`); }
  }

  async function deleteBoard(meta) {
    if (!confirm(`Delete "${meta.name}"? This can't be undone.`)) return;
    try {
      if (meta === board) { boardReady = false; clearTimeout(saveTimer); strokesDirty = viewDirty = false; }
      await saving;
      await store.remove(meta.id);
    } catch (err) {
      setStatus(`Couldn't delete${why(err)}.`);
      if (meta === board) boardReady = true;
      return;
    }
    boards = boards.filter((b) => b !== meta);
    if (meta === board) {
      const next = boards.length ? mostRecent() : await createBoard('Board');
      await openBoard(next.id);
    } else {
      renderBoardList();
    }
  }

  const mostRecent = () => boards.reduce((a, b) => (b.updated > a.updated ? b : a));

  const picCanvas = document.getElementById('pictures');
  const picCtx = picCanvas.getContext('2d');
  const hlCanvas = document.getElementById('highlight');
  const inkCanvas = document.getElementById('ink');
  const invCanvas = document.getElementById('invert');
  const liveCanvas = document.getElementById('live');
  const hlCtx = hlCanvas.getContext('2d');
  const inkCtx = inkCanvas.getContext('2d');
  const invCtx = invCanvas.getContext('2d');
  const flatHighlight = new WeakSet([hlCtx]);
  const layerOf = (st) => (st.color === INVERT ? invCtx : st.hl ? hlCtx : inkCtx);
  const liveCtx = liveCanvas.getContext('2d');
  let dpr = window.devicePixelRatio || 1;
  let renderQueued = false;

  function clearCanvas(ctx) {
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
  }

  function setWorldTransform(ctx) {
    ctx.setTransform(dpr * view.z, 0, 0, dpr * view.z, dpr * view.x, dpr * view.y);
  }

  const screenToWorld = (x, y) => ({ x: (x - view.x) / view.z, y: (y - view.y) / view.z });

  function renderBoard() {
    renderQueued = false;
    clearCanvas(picCtx);
    clearCanvas(hlCtx);
    clearCanvas(inkCtx);
    clearCanvas(invCtx);
    collectNotes();
    setWorldTransform(picCtx);
    setWorldTransform(hlCtx);
    setWorldTransform(inkCtx);
    setWorldTransform(invCtx);
    const a = screenToWorld(0, 0), b = screenToWorld(innerWidth, innerHeight);
    const onScreen = (st) => { const r = boundsOf(st); return r.maxX >= a.x && r.minX <= b.x && r.maxY >= a.y && r.minY <= b.y; };
    for (const st of inLayerOrder(strokes)) {
      if (!onScreen(st)) continue;
      if (st.kind === 'image') paintImage(picCtx, st);
      else if (st.kind === 'note') paintNote(picCtx, st);
      else if (st.kind === 'equation') paintEquation(picCtx, st);
      else if (st.kind === 'graph') paintGraph(picCtx, st);
      else paint(layerOf(st), st, geometryOf(st, view.z), st.size / st.z);
    }
    renderBackground();
    zoomLabel.textContent = `${Math.round(view.z * 100)}%`;
  }

  function requestRender() {
    if (renderQueued) return;
    renderQueued = true;
    requestAnimationFrame(renderBoard);
  }

  function paintCommitted(st) {
    if (renderQueued) return;
    if (!isMark(st)) { requestRender(); return; }
    paint(layerOf(st), st, geometryOf(st, view.z), st.size / st.z);
  }

  function renderBackground() {
    const style = document.body.style, paper = paperOf(board);
    style.setProperty('--paper', paper.color);
    const spacing = DOT_SPACING * view.z;
    if (spacing < DOT_MIN_SPACING || paper.template === 'blank') { style.backgroundImage = 'none'; return; }
    const mod = (n) => ((n % spacing) + spacing) % spacing;
    if (paper.template === 'dots') {
      const r = Math.max(0.5, DOT_RADIUS * view.z);
      style.backgroundImage = `radial-gradient(circle, var(--dot) ${r}px, transparent ${r + 0.5}px)`;
      style.backgroundSize = `${spacing}px ${spacing}px`;
      style.backgroundPosition = `${mod(view.x - spacing / 2)}px ${mod(view.y - spacing / 2)}px`;
      return;
    }
    const t = Math.max(1, PAPER_LINE * view.z), y = mod(view.y - t / 2), x = mod(view.x - t / 2);
    const across = `linear-gradient(to bottom, var(--rule) ${t}px, transparent ${t}px)`;
    if (paper.template === 'lines') {
      style.backgroundImage = across;
      style.backgroundSize = `100% ${spacing}px`;
      style.backgroundPosition = `0 ${y}px`;
    } else {
      style.backgroundImage = `${across}, linear-gradient(to right, var(--rule) ${t}px, transparent ${t}px)`;
      style.backgroundSize = `${spacing}px ${spacing}px, ${spacing}px ${spacing}px`;
      style.backgroundPosition = `0 ${y}px, ${x}px 0`;
    }
  }

  function drawLive() {
    clearCanvas(liveCtx);
    const g = gesture;
    liveCanvas.classList.toggle('inverting', g?.type === 'draw' && g.stroke.color === INVERT);
    const framed = g?.type === 'move' ? g.obj : !g && shiftHeld ? objectHover?.obj : null;
    if (framed) drawObjectFrame(framed);
    if (g?.type === 'move') for (const guide of g.guides || []) drawGuide(guide, g.obj);
    if (finishing) {
      liveCtx.setTransform(dpr, 0, 0, dpr, dpr * finishing.g.off.x, dpr * finishing.g.off.y);
      drawLiveStroke(finishing.g, finishing.g.stroke);
    }
    if (!g) return;
    if (g.type === 'place') {
      const r = placeRect(g);
      liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
      liveCtx.fillStyle = 'rgba(255, 220, 90, 0.35)';
      liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.7)';
      liveCtx.lineWidth = 1.5;
      liveCtx.setLineDash([5, 5]);
      liveCtx.fillRect(r.x, r.y, r.w, r.h);
      liveCtx.strokeRect(r.x, r.y, r.w, r.h);
      liveCtx.setLineDash([]);
      return;
    }
    if (g.type === 'draw') {
      liveCtx.setTransform(dpr, 0, 0, dpr, dpr * g.off.x, dpr * g.off.y);
      const st = g.stroke;
      if (g.snap) {
        const fill = fillShapesOn && g.snap.paths.some((p) => p.closed) ? closedPathOf(g.snap.paths) : null;
        const preview = { kind: 'shape', pen: st.pen, color: liveColor(g, st, g.snap.paths[0].pts), shown: true, hl: st.hl };
        paint(liveCtx, preview, nibShape(preview) ? Ink.nibPath(g.snap.paths, st.size, g.pen) : shapePath(g.snap.paths), st.size, fill);
      }
      else drawLiveStroke(g, st);
      if (!g.snap && !g.snapTried && !g.tooLong) drawHoldRing(g);
      if (showStringOn && g.pen.stabilizer > 0 && !g.snap) {
        liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
        liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.45)';
        liveCtx.lineWidth = 1;
        liveCtx.beginPath();
        liveCtx.moveTo(g.brush.x, g.brush.y);
        liveCtx.lineTo(g.cursor.x, g.cursor.y);
        liveCtx.stroke();
        liveCtx.beginPath();
        liveCtx.arc(g.cursor.x, g.cursor.y, 3, 0, Math.PI * 2);
        liveCtx.stroke();
      }
    } else if (g.type === 'lasso') {
      liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
      liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.7)';
      liveCtx.fillStyle = 'rgba(29, 95, 209, 0.05)';
      liveCtx.lineWidth = 1.5;
      liveCtx.setLineDash([5, 5]);
      liveCtx.beginPath();
      g.pts.forEach((p, i) => (i ? liveCtx.lineTo(p.x, p.y) : liveCtx.moveTo(p.x, p.y)));
      liveCtx.closePath();
      liveCtx.fill();
      liveCtx.stroke();
      liveCtx.setLineDash([]);
    } else if (g.type === 'erase') {
      liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
      liveCtx.strokeStyle = negativeOn ? 'rgba(255, 255, 255, 0.5)' : 'rgba(0, 0, 0, 0.45)';
      liveCtx.lineWidth = 1;
      liveCtx.beginPath();
      liveCtx.arc(g.cursor.x, g.cursor.y, eraserRadius, 0, Math.PI * 2);
      liveCtx.stroke();
    }
  }

  const liveInk = { canvas: document.createElement('canvas'), stroke: null, upto: 0, color: null };
  const liveTip = document.createElement('canvas');
  function drawLiveStroke(g, st) {
    const look = penLook(g.pen, st.z), pts = g.fitter.current(), color = liveColor(g, st, pts);
    const toScreen = (ctx) => ctx.setTransform(dpr, 0, 0, dpr, dpr * g.off.x, dpr * g.off.y);
    for (const canvas of [liveInk.canvas, liveTip]) {
      if (canvas.width !== liveCanvas.width || canvas.height !== liveCanvas.height) {
        canvas.width = liveCanvas.width; canvas.height = liveCanvas.height;
        liveInk.stroke = null;
      }
    }
    const kept = liveInk.canvas.getContext('2d');
    if (liveInk.stroke !== st || liveInk.color !== color) {
      clearCanvas(kept);
      Object.assign(liveInk, { stroke: st, upto: 0, color });
    }
    const settled = Ink.settledCount(pts, g.fitter.out.length, look);
    if (settled > liveInk.upto) {
      toScreen(kept);
      kept.fillStyle = color;
      kept.fill(Ink.outline(pts, st.size, look, liveInk.upto, settled));
      liveInk.upto = settled;
    }
    const tip = liveTip.getContext('2d');
    clearCanvas(tip);
    tip.setTransform(1, 0, 0, 1, 0, 0);
    tip.drawImage(liveInk.canvas, 0, 0);
    toScreen(tip);
    tip.fillStyle = color;
    tip.fill(Ink.outline(pts, st.size, look, liveInk.upto, pts.length));
    liveCtx.setTransform(1, 0, 0, 1, 0, 0);
    liveCtx.globalAlpha = st.hl ? HIGHLIGHT_ALPHA : 1;
    liveCtx.drawImage(liveTip, 0, 0);
    liveCtx.globalAlpha = 1;
  }

  const HOLD_RING_DELAY = 0.3;
  function drawHoldRing(g) {
    const t = (performance.now() - g.stillSince) / SNAP_HOLD_MS;
    if (t < HOLD_RING_DELAY || t >= 1) return;
    const k = (t - HOLD_RING_DELAY) / (1 - HOLD_RING_DELAY);
    liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    liveCtx.lineWidth = 2;
    liveCtx.lineCap = 'round';
    liveCtx.globalAlpha = Math.min(1, k * 3);
    liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.18)';
    liveCtx.beginPath();
    liveCtx.arc(g.cursor.x, g.cursor.y, 11, 0, Math.PI * 2);
    liveCtx.stroke();
    liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.85)';
    liveCtx.beginPath();
    liveCtx.arc(g.cursor.x, g.cursor.y, 11, -Math.PI / 2, -Math.PI / 2 + k * Math.PI * 2);
    liveCtx.stroke();
    liveCtx.globalAlpha = 1;
  }

  function dotSnapper(g, reach) {
    const step = DOT_SPACING * g.stroke.z;
    if (step < DOT_MIN_SPACING) return null;
    const { template } = paperOf(board);
    if (template !== 'dots' && template !== 'grid') return null;
    const near = (v) => Math.round(v / step) * step;
    return {
      step,
      point(p) {
        const d = { x: near(p.x), y: near(p.y) };
        return Math.hypot(d.x - p.x, d.y - p.y) <= reach(step) ? d : null;
      },
      span(a, b) {
        const a1 = near(a);
        if (Math.abs(a1 - a) > reach(step)) return [a, b];
        if (b - a < 0.6 * step) return [a1, a1 + b - a];
        return [a1, a1 + Math.max(1, Math.round((b - a) / step)) * step];
      },
    };
  }
  const lineReach = (step) => Math.min(DOT_SNAP_PX, step / 4);
  const shapeReach = (step) => SHAPE_DOT_SNAP * step;

  function segmentToDots(g, name, a, b) {
    const dots = dotSnapper(g, lineReach);
    const A = dots?.point(a) || a, B = dots?.point(b);
    return Shapes.segment(name, { x: A.x, y: A.y }, B || { x: b.x, y: b.y }, !B);
  }

  const shifted = (pts, dx, dy) => pts.map((p) => ({ x: p.x + dx, y: p.y + dy }));
  const area = (pts) => Math.abs(pts.reduce((s, p, i) => { const q = pts[(i + 1) % pts.length]; return s + p.x * q.y - q.x * p.y; }, 0)) / 2;

  function slideToDot(dots, pts, anchors) {
    let best = null;
    for (const a of anchors) {
      const d = dots.point(a);
      if (d && (!best || Math.hypot(d.x - a.x, d.y - a.y) < best.dist)) best = { dx: d.x - a.x, dy: d.y - a.y, dist: Math.hypot(d.x - a.x, d.y - a.y) };
    }
    return best ? shifted(pts, best.dx, best.dy) : pts;
  }

  function shapeToDots(g, shape) {
    const { name, paths } = shape;
    if (name === 'line' || name === 'arrow') {
      const shaft = paths[0].pts;
      return segmentToDots(g, name, shaft[0], shaft[shaft.length - 1]);
    }
    const dots = dotSnapper(g, shapeReach);
    if (!dots) return shape;
    const pts = paths[0].pts;
    const closedShape = (next) => ({ name, paths: [{ closed: true, pts: next }] });
    if (name === 'circle' || name === 'ellipse') {
      const c = { x: pts.reduce((s, p) => s + p.x, 0) / pts.length, y: pts.reduce((s, p) => s + p.y, 0) / pts.length };
      return closedShape(slideToDot(dots, pts, [c]));
    }
    const upright = name === 'rectangle' && pts[0].y === pts[1].y && pts[1].x === pts[2].x;
    if (upright) {
      const [x0, x1] = dots.span(pts[0].x, pts[1].x), [y0, y1] = dots.span(pts[0].y, pts[2].y);
      return closedShape([{ x: x0, y: y0 }, { x: x1, y: y0 }, { x: x1, y: y1 }, { x: x0, y: y1 }]);
    }
    if (name !== 'rectangle') {
      const moved = pts.map((p) => dots.point(p) || p);
      const distinct = new Set(moved.map((p) => `${p.x},${p.y}`)).size === moved.length;
      if (distinct && area(moved) > 0.5 * area(pts) && area(moved) < 2 * area(pts)) return closedShape(moved);
    }
    return closedShape(slideToDot(dots, pts, pts));
  }

  let frameRequested = false;
  function strokeLength(g) {
    const p = g.stroke.pts;
    g.length ??= 0;
    for (let i = Math.max(1, g.lengthAt || 0); i < p.length; i++) g.length += Math.hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    g.lengthAt = p.length;
    return g.length;
  }

  function requestFrame() {
    if (frameRequested) return;
    frameRequested = true;
    requestAnimationFrame(frame);
  }

  function frame(now) {
    frameRequested = false;
    if (finishing) stepFinishing(now);
    const g = gesture;
    if (g && g.type === 'draw') {
      if (g.pen.cornerAngle < 180 && now - g.lastMoveT > REST_MS) reel(g, now);
      if (!g.tooLong && strokeLength(g) > SNAP_MAX_LENGTH) g.tooLong = true;
      if (!g.snap && !g.snapTried && !g.tooLong && now - g.stillSince >= SNAP_HOLD_MS) {
        g.snapTried = true;
        g.snap = Shapes.recognize([...g.stroke.pts, ...catchUpPoints(g).map((p) => toDraw(g, p))]);
        if (g.snap) g.snap = shapeToDots(g, g.snap);
        if (g.snap) { g.snapAt = { ...g.cursor }; Sounds.play('snap'); }
      }
    }
    drawLive();
    if ((g && g.type === 'draw') || finishing) requestFrame();
  }

  function resize() {
    dpr = window.devicePixelRatio || 1;
    for (const canvas of [picCanvas, hlCanvas, inkCanvas, invCanvas, liveCanvas]) {
      canvas.width = Math.round(innerWidth * dpr);
      canvas.height = Math.round(innerHeight * dpr);
      canvas.style.width = `${innerWidth}px`;
      canvas.style.height = `${innerHeight}px`;
    }
    renderBoard();
    drawLive();
  }

  const viewLocked = () => gesture && gesture.type !== 'pan';

  function panBy(dx, dy) {
    if (viewLocked()) return;
    view.x += dx;
    view.y += dy;
    requestRender();
    markViewDirty();
  }

  function zoomAt(sx, sy, factor) {
    if (viewLocked()) return;
    const z = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, view.z * factor));
    const w = screenToWorld(sx, sy);
    view.x = sx - w.x * z;
    view.y = sy - w.y * z;
    view.z = z;
    requestRender();
    markViewDirty();
  }

  const ARROW_STEP = 150;
  const ARROW_SPEED = 1300;
  const JUMP_FRACTION = 0.85;
  const JUMP_SECONDS = 0.22;
  const ARROW_KEYS = { ArrowLeft: ['x', 1], ArrowRight: ['x', -1], ArrowUp: ['y', 1], ArrowDown: ['y', -1] };
  const arrowAxis = {
    x: { left: 0, sign: 0, repeating: null, step: ARROW_STEP, speed: ARROW_SPEED },
    y: { left: 0, sign: 0, repeating: null, step: ARROW_STEP, speed: ARROW_SPEED },
  };
  let arrowLast = null, arrowRunning = false;

  function arrowStep(now) {
    const dt = arrowLast === null ? 1 / 60 : Math.min(0.05, Math.max(0, (now - arrowLast) / 1000));
    arrowLast = now;
    const moved = { x: 0, y: 0 };
    for (const axis of ['x', 'y']) {
      const a = arrowAxis[axis];
      let budget = a.speed * dt;
      while (budget > 0) {
        if (!a.left) {
          if (!a.repeating) break;
          a.left = a.step;
        }
        const d = Math.min(a.left, budget);
        moved[axis] += a.sign * d;
        a.left -= d;
        budget -= d;
      }
    }
    if ((moved.x || moved.y) && !viewLocked()) {
      view.x += moved.x;
      view.y += moved.y;
      renderBoard();
      markViewDirty();
    }
    if (arrowAxis.x.left || arrowAxis.y.left || arrowAxis.x.repeating || arrowAxis.y.repeating) {
      requestAnimationFrame(arrowStep);
    } else {
      arrowRunning = false;
      arrowLast = null;
    }
  }

  function arrowKey(e, down) {
    const [axis, sign] = ARROW_KEYS[e.key];
    const a = arrowAxis[axis];
    if (!down) {
      if (a.repeating === e.key) a.repeating = null;
      return;
    }
    if (viewLocked()) return;
    if (e.repeat) {
      if (a.sign === sign || !a.left) { a.sign = sign; a.repeating = e.key; }
    } else if (!a.left || a.sign !== sign) {
      a.sign = sign;
      a.step = e.shiftKey ? Math.round(JUMP_FRACTION * (axis === 'x' ? innerWidth : innerHeight)) : ARROW_STEP;
      a.speed = e.shiftKey ? a.step / JUMP_SECONDS : ARROW_SPEED;
      a.left = a.step;
      a.repeating = null;
    }
    if (!arrowRunning) {
      arrowRunning = true;
      requestAnimationFrame(arrowStep);
    }
  }

  const clearArrows = () => { for (const a of Object.values(arrowAxis)) a.repeating = null; };

  const zoomCentre = (factor) => zoomAt(innerWidth / 2, innerHeight / 2, factor);
  const resetZoom = () => zoomCentre(1 / view.z);

  function fitToContent() {
    if (viewLocked()) return;
    if (!strokes.length) { Object.assign(view, { x: 0, y: 0, z: 1 }); requestRender(); markViewDirty(); return; }
    const all = strokes.map(boundsOf);
    const minX = Math.min(...all.map((b) => b.minX)), maxX = Math.max(...all.map((b) => b.maxX));
    const minY = Math.min(...all.map((b) => b.minY)), maxY = Math.max(...all.map((b) => b.maxY));
    const margin = 60, top = 70;
    const z = Math.min(2, Math.max(MIN_ZOOM,
      Math.min((innerWidth - 2 * margin) / (maxX - minX), (innerHeight - top - margin) / (maxY - minY))));
    view.z = z;
    view.x = (innerWidth - (maxX - minX) * z) / 2 - minX * z;
    view.y = top + (innerHeight - top - margin - (maxY - minY) * z) / 2 - minY * z;
    requestRender();
    markViewDirty();
  }

  let gesture = null;
  let spaceHeld = false;
  let shiftHeld = false;
  let objectHover = null;

  const toDraw = (g, p) => ({ x: p.x - g.off.x, y: p.y - g.off.y, v: p.v ?? g.speed });

  function emit(g, t) {
    const b = g.brush, trail = g.trail;
    const last = trail[trail.length - 1];
    let along = 0;
    if (last) {
      const d = Math.hypot(b.x - last.x, b.y - last.y);
      if (d < 0.5) return;
      along = last.along + d;
    }
    trail.push({ x: b.x, y: b.y, t, along });
    let i = trail.length - 1;
    while (i > 0 && t - trail[i - 1].t <= SPEED_WINDOW_MS) i--;
    const first = trail[i === trail.length - 1 ? Math.max(0, i - 1) : i];
    const dt = t - first.t;
    g.speed = dt >= 8 ? (along - first.along) / dt : g.speed;
    const d = toDraw(g, { x: b.x, y: b.y, v: g.speed });
    const p = { x: r1(d.x), y: r1(d.y), v: Math.round(d.v * 1000) / 1000 };
    g.stroke.pts.push(p);
    g.fitter.add(p);
  }

  function stringLength(g) {
    const full = g.pen.stabilizer, H = g.cursors, n = H.length;
    if (!full || n < 2) return 0;
    const span = Math.max(MIN_TURN_SPAN, full * TURN_SPAN_PER_PX);
    let travelled = 0, mid = -1, start = -1;
    for (let i = n - 1; i > 0; i--) {
      travelled += Math.hypot(H[i].x - H[i - 1].x, H[i].y - H[i - 1].y);
      if (mid < 0 && travelled >= span / 2) mid = i - 1;
      if (travelled >= span) { start = i - 1; break; }
    }
    let target = full;
    if (start >= 0) {
      const a = H[start], m = H[mid], c = H[n - 1];
      let turn = Math.abs(Math.atan2(c.y - m.y, c.x - m.x) - Math.atan2(m.y - a.y, m.x - a.x));
      if (turn > Math.PI) turn = 2 * Math.PI - turn;
      target = full * Math.max(MIN_STRING, Math.min(1, 1 - (turn - TURN_IGNORE) / TURN_FULL));
    }
    const step = Math.hypot(H[n - 1].x - H[n - 2].x, H[n - 1].y - H[n - 2].y);
    g.stringLen = target < g.stringLen
      ? Math.max(target, g.stringLen - step * STRING_SHRINK)
      : Math.min(target, g.stringLen + step * STRING_GROW);
    return g.stringLen;
  }

  // The brush heads for the place the pointer was a string's length ago along its own path, not straight for the
  // pointer: so it goes round a sharp turn (the top of an m, a cusp) instead of cutting across it. It moves only
  // once that place is PATH_SLACK away (or the string's length, if shorter), which keeps small tremors out of the line.
  function pull(g, t) {
    const len = stringLength(g), H = g.cursors;
    let tx = g.cursor.x, ty = g.cursor.y, rem = len;
    for (let i = H.length - 1; i > 0 && rem > 0; i--) {
      const seg = Math.hypot(H[i].x - H[i - 1].x, H[i].y - H[i - 1].y);
      if (seg >= rem) {
        const f = rem / seg;
        tx = H[i].x + (H[i - 1].x - H[i].x) * f;
        ty = H[i].y + (H[i - 1].y - H[i].y) * f;
        break;
      }
      rem -= seg;
      tx = H[i - 1].x; ty = H[i - 1].y;
    }
    const dx = tx - g.brush.x, dy = ty - g.brush.y;
    const dist = Math.hypot(dx, dy), slack = Math.min(PATH_SLACK, len); // no string: no lag
    if (dist <= slack) return;
    const k = (dist - slack) / dist;
    g.brush.x += dx * k;
    g.brush.y += dy * k;
    emit(g, t);
  }

  function reel(g, t) {
    const dx = g.cursor.x - g.brush.x, dy = g.cursor.y - g.brush.y;
    if (Math.hypot(dx, dy) < 0.5) return;
    g.brush.x += dx * REEL_PER_FRAME;
    g.brush.y += dy * REEL_PER_FRAME;
    emit(g, t);
  }

  function catchUpPoints(g) {
    const C = g.cursors, b = g.brush;
    let from = C.length - 1, best = Infinity, walked = 0;
    const searchLimit = g.pen.stabilizer * 3 + 20;
    for (let i = C.length - 1; i >= 0 && walked <= searchLimit; i--) {
      const d = Math.hypot(C[i].x - b.x, C[i].y - b.y);
      if (d < best) { best = d; from = i; }
      if (i > 0) walked += Math.hypot(C[i].x - C[i - 1].x, C[i].y - C[i - 1].y);
    }
    return C.slice(from + 1);
  }

  function catchUp(g, t) {
    const plan = catchUpPlan(g);
    if (plan) while (plan.i < plan.path.length) catchUpStep(g, plan, t);
  }
  function catchUpPlan(g) {
    const tail = catchUpPoints(g);
    if (!tail.length) return null;
    const path = [], step = 1.5;
    let prev = { x: g.brush.x, y: g.brush.y };
    for (const p of tail) {
      const d = Math.hypot(p.x - prev.x, p.y - prev.y), n = Math.max(1, Math.ceil(d / step));
      for (let k = 1; k <= n; k++) path.push({ x: prev.x + ((p.x - prev.x) * k) / n, y: prev.y + ((p.y - prev.y) * k) / n });
      prev = p;
    }
    const left = new Float64Array(path.length);
    for (let i = path.length - 2; i >= 0; i--) left[i] = left[i + 1] + Math.hypot(path[i + 1].x - path[i].x, path[i + 1].y - path[i].y);
    return { path, left, total: left[0] + step, len0: g.stringLen, i: 0 };
  }
  function catchUpStep(g, plan, t) {
    const c = plan.path[plan.i], len = (plan.len0 * plan.left[plan.i]) / plan.total;
    plan.i++;
    const dx = c.x - g.brush.x, dy = c.y - g.brush.y, d = Math.hypot(dx, dy);
    if (d <= len) return;
    g.brush.x += (dx * (d - len)) / d;
    g.brush.y += (dy * (d - len)) / d;
    emit(g, t);
  }

  const FINISH_MS = 90;
  let finishing = null;
  function finishLater(g, plan) {
    finishing = { g, plan, perFrame: Math.max(1, Math.ceil(plan.path.length / (FINISH_MS / 16))), timer: setTimeout(settleFinishing, FINISH_MS * 2) };
    requestFrame();
  }
  function stepFinishing(now) {
    const f = finishing;
    for (let k = 0; k < f.perFrame && f.plan.i < f.plan.path.length; k++) catchUpStep(f.g, f.plan, now);
    if (f.plan.i >= f.plan.path.length) settleFinishing();
  }
  function settleFinishing() {
    const f = finishing;
    if (!f) return;
    clearTimeout(f.timer);
    while (f.plan.i < f.plan.path.length) catchUpStep(f.g, f.plan, performance.now());
    finishing = null;
    commit([...strokes, f.g.stroke]);
    paintCommitted(f.g.stroke);
    drawLive();
  }

  function startDraw(e, pen) {
    const p = { x: e.clientX, y: e.clientY };
    gesture = {
      type: 'draw', id: e.pointerId, mask: 1, pen, off: { x: view.x, y: view.y },
      stroke: { kind: 'ink', pen: pen.id, color: pen.color, size: pen.size * view.z, z: view.z, hl: pen.kind === 'highlighter', pts: [] },
      cursor: { ...p }, brush: { ...p }, cursors: [{ ...p }], stringLen: 0, trail: [], speed: 0,
      lastMoveT: e.timeStamp, stillAnchor: { ...p }, stillSince: e.timeStamp, snap: null, snapTried: false,
      fitter: new Ink.Fitter(pen), start: { ...p },
    };
    emit(gesture, e.timeStamp);
    if (e.shiftKey || pen.straight) straighten(gesture);
  }

  function straighten(g) {
    if (g.snap && (g.snap.name === 'line' || g.snap.name === 'arrow')) return;
    const toDrawSpace = (p) => ({ x: p.x - g.off.x, y: p.y - g.off.y });
    g.snap = segmentToDots(g, 'line', toDrawSpace(g.start), toDrawSpace(g.cursor));
  }

  function finishDraw(g) {
    let st;
    const [a, b] = g.snap ? [g.snap.paths[0].pts[0], g.snap.paths[0].pts.at(-1)] : [];
    if (g.snap && g.snap.name === 'line' && Math.hypot(b.x - a.x, b.y - a.y) < 1) g.snap = null;
    if (g.snap) {
      const fill = fillShapesOn && g.snap.paths.some((p) => p.closed);
      st = { kind: 'shape', name: g.snap.name, pen: g.stroke.pen, color: g.stroke.color, size: g.stroke.size, z: g.stroke.z, hl: g.stroke.hl, fill, paths: g.snap.paths };
      if (st.name === 'line' || st.name === 'arrow') st = attachConnector(st);
    } else {
      const plan = catchUpPlan(g);
      if (plan) { finishLater(g, plan); return; }
      st = g.stroke;
    }
    commit([...strokes, st]);
    paintCommitted(st);
  }

  function distToSegment(px, py, a, b) {
    const dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    const t = len2 ? Math.max(0, Math.min(1, ((px - a.x) * dx + (py - a.y) * dy) / len2)) : 0;
    return Math.hypot(px - (a.x + dx * t), py - (a.y + dy * t));
  }

  function hits(st, x, y, reach) {
    if (!isMark(st)) return false;
    const b = boundsOf(st);
    if (x < b.minX - reach || x > b.maxX + reach || y < b.minY - reach || y > b.maxY + reach) return false;
    const dx = x * st.z, dy = y * st.z, dr = reach * st.z;
    for (const line of polylines(st)) {
      if (line.length === 1 && Math.hypot(dx - line[0].x, dy - line[0].y) <= dr) return true;
      for (let i = 1; i < line.length; i++) if (distToSegment(dx, dy, line[i - 1], line[i]) <= dr) return true;
    }
    return false;
  }

  const inBox = (st, w) => w.x >= st.x && w.x <= st.x + st.w && w.y >= st.y && w.y <= st.y + st.h;

  function eraseAt(g, sx, sy) {
    g.cursor = { x: sx, y: sy };
    const w = screenToWorld(sx, sy);
    const reach = eraserRadius / view.z;
    let keep = strokes.filter((st) => (eraseHighlightOnly && !st.hl) || (st.kind === 'equation'
      ? !(w.x >= st.x - reach && w.x <= st.x + st.w + reach && w.y >= st.y - reach && w.y <= st.y + st.h + reach)
      : !hits(st, w.x, w.y, reach + st.size / st.z / 2)));
    if (g.first && keep.length === strokes.length && !eraseHighlightOnly) {
      const box = inLayerOrder(strokes).findLast((st) => (st.kind === 'image' || st.kind === 'note' || st.kind === 'graph') && inBox(st, w));
      if (box) keep = strokes.filter((st) => st !== box);
    }
    g.first = false;
    if (keep.length === strokes.length) return;
    strokes = keep;
    g.changed = true;
    requestRender();
  }

  function finishErase(g) {
    if (g.changed) commit(strokes, g.snapshot);
  }

  function inPolygon(p, poly) {
    let inside = false;
    for (let i = 0, j = poly.length - 1; i < poly.length; j = i++) {
      const a = poly[i], b = poly[j];
      if ((a.y > p.y) !== (b.y > p.y) && p.x < ((b.x - a.x) * (p.y - a.y)) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
  }

  const LASSO_MOST = 0.6, LASSO_PART = 0.15, LASSO_NEAR_X = 0.6, LASSO_NEAR_Y = 0.4, LASSO_TOUCH = 0.15;
  function lassoed(g, withShapes) {
    const poly = g.pts.map((p) => screenToWorld(p.x, p.y));
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const p of poly) { minX = Math.min(minX, p.x); minY = Math.min(minY, p.y); maxX = Math.max(maxX, p.x); maxY = Math.max(maxY, p.y); }
    const eligible = (st) => !st.hl && (st.kind === 'ink' || (withShapes && st.kind === 'shape'));
    const share = (st) => {
      const b = boundsOf(st);
      if (b.maxX < minX || b.minX > maxX || b.maxY < minY || b.minY > maxY) return 0;
      const pts = polylines(st).flat();
      return pts.filter((p) => inPolygon({ x: p.x / st.z, y: p.y / st.z }, poly)).length / pts.length;
    };
    const shares = new Map(strokes.filter(eligible).map((st) => [st, share(st)]));
    const core = [...shares].filter(([, f]) => f >= LASSO_MOST).map(([st]) => st);
    if (!core.length) return core;
    const sizes = core.map((st) => { const b = centreBounds(st); return Math.max(b.maxX - b.minX, b.maxY - b.minY); }).sort((a, b) => a - b);
    const letter = sizes[Math.floor(sizes.length / 2)], padX = LASSO_NEAR_X * letter, padY = LASSO_NEAR_Y * letter;
    const taken = new Set([...shares].filter(([, f]) => f >= LASSO_PART).map(([st]) => st));
    for (let pass = 0; pass < 2; pass++) {
      let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
      for (const st of taken) { const b = centreBounds(st); x0 = Math.min(x0, b.minX); y0 = Math.min(y0, b.minY); x1 = Math.max(x1, b.maxX); y1 = Math.max(y1, b.maxY); }
      for (const st of shares.keys()) {
        if (taken.has(st)) continue;
        const b = centreBounds(st), cx = (b.minX + b.maxX) / 2, cy = (b.minY + b.maxY) / 2;
        const small = Math.max(b.maxX - b.minX, b.maxY - b.minY) <= 1.5 * letter;
        if (small && cx > x0 - padX && cx < x1 + padX && cy > y0 - padY && cy < y1 + padY) taken.add(st);
      }
    }
    const touchTol = LASSO_TOUCH * letter;
    const pointsOf = (st) => polylines(st).flat().map((p) => ({ x: p.x / st.z, y: p.y / st.z }));
    const touches = (st) => {
      const b = centreBounds(st), mine = pointsOf(st);
      for (const other of taken) {
        const o = centreBounds(other);
        if (o.minX > b.maxX + touchTol || o.maxX < b.minX - touchTol || o.minY > b.maxY + touchTol || o.maxY < b.minY - touchTol) continue;
        const theirs = pointsOf(other);
        for (const p of mine) for (const q of theirs) if (Math.abs(p.x - q.x) < touchTol && Math.abs(p.y - q.y) < touchTol) return true;
      }
      return false;
    };
    for (let pass = 0; pass < 2; pass++) {
      for (const [st, f] of shares) if (!taken.has(st) && f > 0 && touches(st)) taken.add(st);
    }
    const extra = [...taken].filter((st) => !core.includes(st));
    return strokes.filter((st) => core.includes(st) || extra.includes(st));
  }

  function finishLasso(g) {
    if (g.tool === MATHS) { finishMathsLasso(g); return; }
    const hint = 'Draw a loop around some handwriting to neaten it.';
    const chosen = g.pts.length < 3 ? [] : lassoed(g, false);
    if (!chosen.length) { notify(hint); return; }
    const result = Neaten.apply(chosen.map((st) => st.pts.map((p) => ({ x: p.x / st.z, y: p.y / st.z }))));
    const replaced = new Map(chosen.map((st, i) => [st, {
      kind: 'ink', pen: st.pen, color: st.color, size: st.size, z: st.z, hl: st.hl,
      pts: result.strokes[i].map((q, j) => ({ x: q.x * st.z, y: q.y * st.z, v: st.pts[j].v })),
    }]));
    commit(strokes.map((st) => replaced.get(st) || st));
    requestRender();
    const what = result.levelled ? 'Smoothed and levelled' : 'Smoothed';
    notify(`${what} ${chosen.length} stroke${chosen.length === 1 ? '' : 's'}. Press Ctrl+Z to undo.`);
  }

  const short = (text, n = 60) => (text.length > n ? `${text.slice(0, n - 1)}…` : text);

  function mathsTrouble(err) {
    const reason = why(err);
    if (reason) return reason;
    if (location.protocol === 'file:') return ' because the board has to be opened through its local server for this';
    if (!navigator.onLine || /fetch|network|load|import/i.test(String(err?.message))) {
      return " because the maths reader couldn't be downloaded. It needs the internet the first time";
    }
    return '';
  }

  async function finishMathsLasso(g) {
    const moved = g.pts.reduce((d, p) => Math.max(d, Math.hypot(p.x - g.pts[0].x, p.y - g.pts[0].y)), 0);
    if (moved < 4) {
      const hit = objectUnder(g.pts[0].x, g.pts[0].y);
      if (hit?.obj.kind === 'equation') editEquation(hit.obj);
      else typeEquation(screenToWorld(g.pts[0].x, g.pts[0].y));
      return;
    }
    const chosen = g.pts.length < 3 ? [] : lassoed(g, true);
    if (!chosen.length) { notify('Draw a loop around some handwritten maths to typeset it.'); return; }
    const lines = Lines.split(chosen.map(centreBounds)).map((ids) => ids.map((i) => chosen[i]));
    const ink = new Map();
    for (const st of chosen) ink.set(st.color, (ink.get(st.color) || 0) + polylines(st).flat().length);
    let color = [...ink].sort((a, b) => b[1] - a[1])[0][0];
    if (color === INVERT) color = '#000000';

    const openBoardId = board?.id;
    setStatus(lines.length > 1 ? `Reading ${lines.length} lines of maths…` : 'Reading the maths…');
    const read = [];
    let failed = 0;
    for (const [k, line] of lines.entries()) {
      if (lines.length > 1) setStatus(`Reading line ${k + 1} of ${lines.length}…`);
      const writing = writingOf(line);
      let tex, size;
      try {
        tex = await Maths.read(writing.area, writing.draw, (done, total) => {
          setStatus(`Getting the maths reader ready, only needed once: ${Math.round(done * 100)}% of ${Math.round(total / 1e6)} MB…`);
        });
      } catch (err) {
        setStatus(`Couldn't read the maths${mathsTrouble(err)}.`);
        return;
      }
      if (board?.id !== openBoardId || !boardReady) return;
      tex = Algebra.fromText(tex);
      if (tex && endsWithEquals(line)) tex = upToLastEquals(tex);
      if (!tex) { failed++; continue; }
      try {
        size = await Maths.typeset(tex);
      } catch (err) {
        if (lines.length === 1) {
          setStatus(/LaTeX/.test(err.message) ? `Couldn't make sense of that as maths (read "${short(tex)}").` : `Couldn't typeset the maths${mathsTrouble(err)}.`);
          return;
        }
        failed++;
        continue;
      }
      if (board?.id !== openBoardId || !boardReady) return;
      read.push({ line, writing, tex, size });
    }
    if (!read.length) { notify("Couldn't read that as maths. Try writing it a little larger or neater."); return; }
    if (!read.every((r) => r.line.every((st) => strokes.includes(st)))) {
      notify('That writing changed while it was being read. Loop round it again.');
      return;
    }
    const scales = read.map(({ writing: { minX, minY, maxX, maxY, reach }, size }) => {
      const fitH = Math.max(maxY - minY + reach, 1) / size.h, fitW = Math.max(maxX - minX + reach, 1) / size.w;
      return equationScale(Math.min(fitH, Math.sqrt(fitH * fitW)));
    });
    const shared = [...scales].sort((a, b) => a - b)[Math.floor((scales.length - 1) / 2)];
    const equations = read.map(({ writing: { minX, minY, maxY }, tex, size }, k) => {
      const scale = read.length > 1 ? shared : scales[k];
      const w = size.w * scale, h = size.h * scale;
      return { kind: 'equation', x: minX, y: (minY + maxY) / 2 - h / 2, w, h, tex, color };
    });
    const gone = new Set(read.flatMap((r) => r.line));
    commit([...strokes.filter((st) => !gone.has(st)), ...equations]);
    requestRender();
    Sounds.play('typeset');
    const texs = equations.map((e) => e.tex).join(' \\\\ ');
    let copied = false;
    try { await navigator.clipboard.writeText(texs); copied = true; } catch {}
    if (equations.length === 1) {
      notify(`Typeset as ${short(texs, 40)}${copied ? ' (LaTeX copied)' : ''}. Click it to edit, Ctrl+Z for your writing.`);
    } else {
      notify(`Typeset ${equations.length} lines${failed ? `; ${failed} couldn't be read and stayed as writing` : ''}${copied ? ' (LaTeX copied)' : ''}. Ctrl+Z for your writing.`);
    }
    if (equations.length === 1) respondTo(equations[0]);
    else respondToLines(equations);
  }

  function centreBounds(st) {
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const p of polylines(st).flat()) {
      minX = Math.min(minX, p.x / st.z); minY = Math.min(minY, p.y / st.z); maxX = Math.max(maxX, p.x / st.z); maxY = Math.max(maxY, p.y / st.z);
    }
    return { minX, minY, maxX, maxY };
  }

  function endsWithEquals(line) {
    if (line.length < 3) return false;
    const boxes = line.map(centreBounds).sort((a, b) => b.maxX - a.maxX);
    const [p, q] = boxes;
    const dash = (b) => b.maxX - b.minX > 2 * Math.max(b.maxY - b.minY, 1e-6);
    if (!dash(p) || !dash(q)) return false;
    const w = Math.max(p.maxX - p.minX, q.maxX - q.minX), short = Math.min(p.maxX - p.minX, q.maxX - q.minX);
    const overlap = Math.min(p.maxX, q.maxX) - Math.max(p.minX, q.minX);
    const gap = Math.abs((p.minY + p.maxY) / 2 - (q.minY + q.maxY) / 2);
    if (overlap < 0.6 * short || gap > 1.2 * w || gap < 0.05 * w) return false;
    const start = Math.min(p.minX, q.minX);
    return boxes.slice(2).every((b) => b.maxX <= start + 0.25 * w);
  }
  function upToLastEquals(tex) {
    let depth = 0, last = -1;
    for (let i = 0; i < tex.length; i++) {
      if (tex[i] === '\\') i++;
      else if (tex[i] === '{') depth++;
      else if (tex[i] === '}') depth--;
      else if (tex[i] === '=' && depth === 0) last = i;
    }
    return last === -1 ? tex : tex.slice(0, last + 1);
  }

  function writingOf(line) {
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const st of line) {
      const b = centreBounds(st);
      minX = Math.min(minX, b.minX); minY = Math.min(minY, b.minY); maxX = Math.max(maxX, b.maxX); maxY = Math.max(maxY, b.maxY);
    }
    const reach = Math.max(...line.map((st) => st.size / st.z));
    const area = { minX: minX - reach, minY: minY - reach, maxX: maxX + reach, maxY: maxY + reach };
    const extents = line.map((st) => { const b = centreBounds(st); return Math.max(b.maxX - b.minX, b.maxY - b.minY); }).sort((a, b) => a - b);
    const width = Math.max(extents[Math.floor(extents.length / 2)] * READ_INK, 0.5);
    const draw = (ctx) => {
      ctx.strokeStyle = '#000';
      ctx.lineWidth = width;
      ctx.lineCap = ctx.lineJoin = 'round';
      for (const st of line) for (const pts of polylines(st)) {
        ctx.beginPath();
        pts.forEach((p, k) => (k ? ctx.lineTo(p.x / st.z, p.y / st.z) : ctx.moveTo(p.x / st.z, p.y / st.z)));
        if (pts.length === 1) ctx.lineTo(pts[0].x / st.z + 0.01, pts[0].y / st.z);
        ctx.stroke();
      }
    };
    return { minX, minY, maxX, maxY, reach, area, draw };
  }

  async function retexed(st, tex) {
    const [size, old] = await Promise.all([Maths.typeset(tex), Maths.typeset(st.tex).catch(() => null)]);
    const k = old ? st.h / old.h : st.h / size.h, h = size.h * k;
    return { ...stripCache(st), tex, w: size.w * k, h, y: st.y + st.h / 2 - h / 2 };
  }

  function equationScale(fit) {
    const step = Math.round(Math.log(fit) / Math.log(EQUATION_STEP));
    return EQUATION_STEP ** Math.min(12, Math.max(-8, step));
  }

  const texPanel = document.getElementById('tex-panel'), texInput = document.getElementById('tex-input'), texPreview = document.getElementById('tex-preview');
  const TEX_KEYS = [
    ['\\frac{}{}', 'a/b', 'Fraction'], ['\\sqrt{}', '√', 'Square root'], ['^{}', 'xⁿ', 'Power'], ['_{}', 'xₙ', 'Subscript'],
    ['\\int  \\, dx', '∫', 'Integral'], ['\\sum_{k=1}^{n} ', 'Σ', 'Sum'], ['\\lim_{x \\to } ', 'lim', 'Limit'],
    ['\\frac{d}{dx} ', 'd/dx', 'Derivative'], ['\\pi', 'π', 'Pi'], ['\\theta', 'θ', 'Theta'], ['\\cdot', '·', 'Times'],
    ['\\le', '≤', 'At most'], ['\\ge', '≥', 'At least'], ['\\sin', 'sin', 'Sine'], ['\\log_{}', 'log', 'Logarithm'],
  ];
  for (const [snippet, label, name] of TEX_KEYS) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'tex-key';
    btn.textContent = label;
    btn.title = `${name}: ${snippet.trim()}`;
    btn.setAttribute('aria-label', `Insert ${name.toLowerCase()}`);
    btn.addEventListener('click', () => {
      const { selectionStart: a, selectionEnd: b, value } = texInput;
      const chosen = value.slice(a, b), hole = snippet.indexOf('{}');
      const filled = hole >= 0 ? snippet.slice(0, hole + 1) + chosen + snippet.slice(hole + 1) : snippet + chosen;
      texInput.setRangeText(filled, a, b, 'end');
      const nextHole = filled.indexOf('{}', hole >= 0 && chosen ? hole + chosen.length + 2 : 0);
      const caret = a + (chosen && hole >= 0 ? (nextHole >= 0 ? nextHole + 1 : filled.length) : hole >= 0 ? hole + 1 : filled.length);
      texInput.setSelectionRange(caret, caret);
      texInput.focus();
      previewTeX();
    });
    document.getElementById('tex-keys').append(btn);
  }
  let texPreviewToken = 0;
  async function previewTeX() {
    const token = ++texPreviewToken, tex = Algebra.fromText(texInput.value);
    if (!tex) { texPreview.textContent = ''; return; }
    try {
      const { markup, w, h } = await Maths.typeset(tex);
      if (token !== texPreviewToken) return;
      const img = new Image();
      const color = getComputedStyle(texPreview).color;
      img.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(markup.replace('<svg', `<svg color="${color}"`))}`;
      img.alt = tex;
      img.style.height = `${Math.round(h * 1.4)}px`;
      img.style.width = `${Math.round(w * 1.4)}px`;
      texPreview.replaceChildren(img);
      texPreview.classList.remove('invalid');
    } catch (err) {
      if (token !== texPreviewToken) return;
      texPreview.textContent = /LaTeX/.test(err.message) ? 'Not valid LaTeX yet' : "Can't show a preview right now";
      texPreview.classList.add('invalid');
    }
  }
  texInput.addEventListener('input', previewTeX);
  let texDone = null;
  function closeTeX(result) {
    if (!texDone) return;
    const done = texDone;
    texDone = null;
    texPanel.hidden = true;
    done(result);
  }
  texPanel.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Enter' && !e.shiftKey && e.target === texInput) { e.preventDefault(); closeTeX(texInput.value); }
    else if (e.key === 'Escape') { e.preventDefault(); closeTeX(null); }
  });
  texPanel.addEventListener('keyup', (e) => e.stopPropagation());
  document.getElementById('apply-tex').addEventListener('click', () => closeTeX(texInput.value));
  document.getElementById('close-tex').addEventListener('click', () => closeTeX(null));
  function editTeX(tex, st) {
    closeTeX(null);
    closePopovers();
    texInput.value = tex;
    texPanel.hidden = false;
    const r = texPanel.getBoundingClientRect(), s = { x: st.x * view.z + view.x, y: (st.y + st.h) * view.z + view.y };
    texPanel.style.left = `${Math.round(Math.min(innerWidth - r.width - 12, Math.max(12, s.x)))}px`;
    texPanel.style.top = `${Math.round(Math.min(innerHeight - r.height - 12, Math.max(64, s.y + 12)))}px`;
    texInput.focus();
    texInput.select();
    previewTeX();
    return new Promise((resolve) => { texDone = resolve; });
  }

  const TYPED_SIZE = 40;
  async function typeEquation(at) {
    const openBoardId = board?.id;
    const place = { x: at.x, y: at.y, w: 0, h: 0 };
    notify('Type maths the way you would say it (x^2-5x+6=0, derivative of sin x, integrate x^2 from 0 to 1, factor x^2-1) or as LaTeX.');
    const tex = Algebra.fromText((await editTeX('', place)) ?? '');
    if (!tex || board?.id !== openBoardId || !boardReady) return;
    if (tex.length > MAX_TEX_CHARS) { notify('That LaTeX is too long.'); return; }
    let size, ref;
    try {
      [size, ref] = await Promise.all([Maths.typeset(tex), Maths.typeset('x + y = 3')]);
    } catch (err) {
      setStatus(/LaTeX/.test(err.message) ? "That LaTeX has a mistake in it, so nothing was added." : `Couldn't typeset it${mathsTrouble(err)}.`);
      return;
    }
    if (board?.id !== openBoardId || !boardReady) return;
    const k = equationScale(TYPED_SIZE / view.z / ref.h);
    const equation = { kind: 'equation', x: at.x, y: at.y - (size.h * k) / 2, w: size.w * k, h: size.h * k, tex, color: '#1f2328' };
    if (isPen(lastPen) && lastPen.color !== INVERT && lastPen.kind !== 'highlighter' && HEX_COLOR.test(lastPen.color)) equation.color = lastPen.color;
    commit([...strokes, equation]);
    requestRender();
    Sounds.play('typeset');
    respondTo(equation);
  }

  async function editEquation(st) {
    const shown = st.ask ?? st.tex;
    const answer = await editTeX(shown, st);
    const tex = answer == null ? null : Algebra.fromText(answer);
    if (!tex || tex === shown) return;
    if (tex.length > MAX_TEX_CHARS) { notify('That LaTeX is too long.'); return; }
    let next;
    try {
      next = await retexed(st, tex);
    } catch (err) {
      setStatus(/LaTeX/.test(err.message) ? "That LaTeX has a mistake in it, so the equation wasn't changed." : `Couldn't typeset it${mathsTrouble(err)}.`);
      return;
    }
    if (!strokes.includes(st)) return;
    delete next.ask;
    let list = strokes.map((o) => (o === st ? next : o));
    if (next.id) {
      const curve = !Algebra.ready() || Algebra.plot(tex, boardVariables());
      list = list.flatMap((o) => (o.kind === 'graph' && o.of === next.id ? (curve ? [{ ...o, tex }] : []) : [o]));
      list = followConnectors(list, new Set([next.id]));
    }
    const isTick = (o) => o.kind === 'equation' && o.solved && /^\\(checkmark|times)$/.test(o.tex);
    const beside = (o) => isTick(o) && o.y + o.h / 2 > st.y && o.y + o.h / 2 < st.y + st.h && o.x > st.x + st.w / 2 && o.x < st.x + st.w + 3 * o.h;
    const gap = st.h * 0.35;
    const oldAnswer = (o) => o.kind === 'equation' && o.solved && !isTick(o) && (
      (Math.abs(o.x - st.x) < 1 && Math.abs(o.y - (st.y + st.h + gap)) < 1)
      || (Math.abs(o.x - (st.x + st.w + gap * 2)) < 1 && Math.abs(o.y + o.h / 2 - (st.y + st.h / 2)) < 1));
    const hadMark = list.some(beside);
    list = list.filter((o) => !beside(o) && !oldAnswer(o));
    commit(list);
    requestRender();
    Sounds.play('typeset');
    notify(hadMark ? 'Equation changed; its ✓/✗ was taken away. Loop round the lines again to check them. Ctrl+Z to undo.' : 'Equation changed. Press Ctrl+Z to undo.');
    respondTo(next);
  }

  function allowed(r, tex) {
    if (r.type === 'answer') return Algebra.sides(tex).length === 1 ? mathsPrefs.value : mathsPrefs.answer;
    if (r.type === 'define') return mathsPrefs.variables;
    if (r.type === 'explain') return true;
    return mathsPrefs[r.type];
  }

  async function respondTo(eq) {
    try {
      await Algebra.load();
    } catch (err) {
      setStatus(`Couldn't work out the maths${mathsTrouble(err)}.`);
      return;
    }
    if (!strokes.includes(eq)) return;
    const scope = boardVariables(eq);
    const r = Algebra.respond(eq.tex, scope);
    if (!r || !allowed(r, eq.tex)) return;
    if (r.type === 'explain') { setStatus(r.text); return; }
    const gap = eq.h * 0.35;
    if (r.type === 'answer') {
      let next;
      try { next = await retexed(eq, `${eq.tex} ${r.tex}`); } catch { return; }
      if (!strokes.includes(eq)) return;
      next.ask = eq.tex;
      commit(strokes.map((o) => (o === eq ? next : o)));
      requestRender();
      notify('Answered. Press Ctrl+Z to take the answer back; click it with the maths tool to change the question.');
    } else if (r.type === 'solve') {
      let size, own;
      const shown = (mathsPrefs.working && Algebra.working(eq.tex, scope)) || r.tex;
      try { [size, own] = await Promise.all([Maths.typeset(shown), Maths.typeset(eq.tex)]); } catch { return; }
      if (!strokes.includes(eq)) return;
      const k = (eq.h / own.h) * (shown === r.tex ? 1 : WORKING_SCALE), spot = freeSpot(eq, size.w * k, size.h * k, gap);
      commit([...strokes, { kind: 'equation', ...spot, w: size.w * k, h: size.h * k, tex: shown, color: eq.color, solved: true }]);
      requestRender();
      notify(spot.y > eq.y + eq.h ? 'Solved underneath. Press Ctrl+Z to take it back.' : 'Solved (beside it, as the space underneath is taken). Press Ctrl+Z to take it back.');
    } else if (r.type === 'define') {
      const updated = await refreshAnswers();
      notify(`${r.name} is now ${r.value} for answers and graphs on this board${updated ? `; ${updated} answer${updated === 1 ? '' : 's'} updated` : ''}.`);
    } else if (r.type === 'graph') {
      if (!(eq.id && strokes.some((o) => o.kind === 'graph' && o.of === eq.id))) {
        const source = eq.id ? eq : { ...eq, id: objectId(), _img: eq._img, _imgColor: eq._imgColor };
        commit([...strokes.map((o) => (o === eq ? source : o)), newGraph(source, gap)]);
        requestRender();
      }
      const updated = await refreshAnswers();
      notify(`Graphed underneath${updated ? `; ${updated} answer${updated === 1 ? '' : 's'} updated` : ''}. Shift+drag to move or resize it; Ctrl+Z takes it back.`);
    }
  }

  function freeSpot(eq, w, h, gap) {
    const m = gap * 0.6;
    const clear = (x, y) => !strokes.some((o) => {
      if (o === eq) return false;
      const b = boundsOf(o);
      return b.minX < x + w + m && b.maxX > x - m && b.minY < y + h + m && b.maxY > y - m;
    });
    const below = { x: eq.x, y: eq.y + eq.h + gap };
    if (clear(below.x, below.y)) return below;
    const right = { x: eq.x + eq.w + gap * 2, y: eq.y + eq.h / 2 - h / 2 };
    if (clear(right.x, right.y)) return right;
    let y = below.y;
    for (let k = 0; k < 40; k++) {
      const blocking = strokes.filter((o) => {
        if (o === eq) return false;
        const b = boundsOf(o);
        return b.minX < below.x + w + m && b.maxX > below.x - m && b.minY < y + h + m && b.maxY > y - m;
      });
      if (!blocking.length) return { x: below.x, y };
      y = Math.max(...blocking.map((o) => boundsOf(o).maxY)) + m + 1;
    }
    return below;
  }

  const MARK_RIGHT = '#178a3c', MARK_WRONG = '#d1361d';
  async function respondToLines(eqs) {
    try {
      await Algebra.load();
    } catch (err) {
      setStatus(`Couldn't work out the maths${mathsTrouble(err)}.`);
      return;
    }
    if (!eqs.every((eq) => strokes.includes(eq))) return;
    const texs = eqs.map((eq) => eq.tex), scope = boardVariables(eqs);
    const each = async () => { for (const eq of eqs) await respondTo(strokes.find((o) => o === eq) || eq); };
    if (texs.every((t) => Algebra.respond(t, scope)?.type === 'define')) { await each(); return; }
    const sys = mathsPrefs.solve ? Algebra.system(texs, scope) : null;
    if (sys) {
      const last = eqs.reduce((a, b) => (b.y + b.h > a.y + a.h ? b : a));
      let size, own;
      const shown = (mathsPrefs.working && Algebra.systemWorking(texs, scope)) || sys.tex;
      try { [size, own] = await Promise.all([Maths.typeset(shown), Maths.typeset(last.tex)]); } catch { return; }
      if (!eqs.every((eq) => strokes.includes(eq))) return;
      const k = (last.h / own.h) * (shown === sys.tex ? 1 : WORKING_SCALE);
      const left = Math.min(...eqs.map((eq) => eq.x));
      const spot = freeSpot({ ...last, x: left }, size.w * k, size.h * k, last.h * 0.35);
      const answer = { kind: 'equation', ...spot, w: size.w * k, h: size.h * k, tex: shown, color: last.color, solved: true };
      commit([...strokes, answer]);
      const curves = texs.every((t) => Algebra.plot(t, scope)) && texs.every((t) => /x/.test(t) && /y/.test(t) || /^\s*y\s*=/.test(t));
      if (mathsPrefs.graph && curves) {
        commit([...strokes, newGraph(answer, answer.h * 0.35, texs)]);
        notify('Solved the system underneath, and graphed it: the dots are where the curves meet. Ctrl+Z takes each back.');
      } else {
        notify('Solved the system underneath. Press Ctrl+Z to take it back.');
      }
      requestRender();
      return;
    }
    const checks = mathsPrefs.steps ? Algebra.steps(texs, scope) : null;
    if (checks && checks.some((ok) => ok === true)) {
      const marks = [];
      for (let i = 1; i < eqs.length; i++) {
        const eq = eqs[i], ok = checks[i];
        let size;
        try { size = await Maths.typeset(ok ? '\\checkmark' : '\\times'); } catch { return; }
        const h = Math.min(eq.h, 60) * 0.7, w = (size.w / size.h) * h;
        marks.push({ kind: 'equation', x: eq.x + eq.w + h * 0.5, y: eq.y + eq.h / 2 - h / 2, w, h, tex: ok ? '\\checkmark' : '\\times', color: ok ? MARK_RIGHT : MARK_WRONG, solved: true });
      }
      if (!eqs.every((eq) => strokes.includes(eq))) return;
      commit([...strokes, ...marks]);
      requestRender();
      const wrong = checks.findIndex((ok, i) => i > 0 && !ok);
      notify(wrong < 0
        ? `Every step checks out (${checks.length - 1} step${checks.length === 2 ? '' : 's'}). Ctrl+Z takes the ticks back.`
        : `Line ${wrong + 1} doesn't follow from the line above it. Ctrl+Z takes the marks back.`);
      return;
    }
    await each();
  }

  async function refreshAnswers() {
    const updates = new Map();
    for (const st of strokes) {
      if (st.kind !== 'equation' || st.solved) continue;
      const ask = st.ask ?? (Algebra.sides(st.tex).length === 1 ? st.tex : null);
      if (!ask) continue;
      const r = Algebra.respond(ask, boardVariables(st));
      if (r?.type !== 'answer' || !allowed(r, ask) || `${ask} ${r.tex}` === st.tex) continue;
      try {
        const next = await retexed(st, `${ask} ${r.tex}`);
        next.ask = ask;
        updates.set(st, next);
      } catch {}
    }
    if (!updates.size) return 0;
    commit(strokes.map((o) => updates.get(o) || o));
    requestRender();
    return updates.size;
  }

  function newGraph(eq, gap, texs = null) {
    const w = GRAPH_W / view.z, h = GRAPH_H / view.z, sy = (GRAPH_SPAN * h) / w;
    let cy = 0, cx = 0;
    const plot = plotOf(eq.tex).plot;
    const keys = texs ? meetingPoints(texs.map((t) => plotOf(t).plot), -GRAPH_SPAN / 2, GRAPH_SPAN / 2, -1e6, 1e6)
      : plot?.kind === 'y' ? keyPoints(plot.f, -GRAPH_SPAN / 2, GRAPH_SPAN / 2, -1e6, 1e6) : [];
    if (keys.length) {
      const step = niceStep(sy / 8);
      const lo = Math.min(...keys.map((p) => p.y)), hi = Math.max(...keys.map((p) => p.y));
      if (lo < -sy / 2 + step || hi > sy / 2 - step) cy = Math.round(((lo + hi) / 2) / step) * step;
      const mx = keys.reduce((t, p) => t + p.x, 0) / keys.length;
      if (Math.abs(mx) > GRAPH_SPAN / 3) cx = Math.round(mx / step) * step;
    } else if (!texs && plot?.kind === 'y') {
      const ys = [];
      for (let k = 0; k <= 200; k++) { const v = plot.f(-GRAPH_SPAN / 2 + (GRAPH_SPAN * k) / 200); if (Number.isFinite(v)) ys.push(v); }
      if (ys.length && ys.filter((v) => Math.abs(v) <= sy / 2).length < ys.length / 2) {
        ys.sort((a, b) => a - b);
        const step = niceStep(sy / 8);
        cy = Math.round(ys[ys.length >> 1] / step) * step;
      }
    }
    const graph = { kind: 'graph', id: objectId(), ...freeSpot(eq, w, h, gap), w, h, tex: texs ? texs.join('\n') : eq.tex, color: eq.color, view: { cx, cy, sx: GRAPH_SPAN } };
    if (!texs) graph.of = eq.id;
    return graph;
  }

  function endActive() {
    settleFinishing();
    const g = gesture;
    if (!g) return;
    gesture = null;
    if (g.type === 'draw') finishDraw(g);
    else if (g.type === 'erase') finishErase(g);
    else if (g.type === 'lasso') finishLasso(g);
    else if (g.type === 'move') finishObjectDrag(g);
    else if (g.type === 'place') finishPlace(g);
    updateCursor();
    drawLive();
  }

  liveCanvas.addEventListener('pointerdown', (e) => {
    endActive();
    closePopovers();
    closeDrawer();
    document.activeElement?.blur?.();
    const p = { x: e.clientX, y: e.clientY };
    if (e.button === 1 || (e.button === 0 && spaceHeld)) {
      gesture = { type: 'pan', id: e.pointerId, mask: BUTTON_BITS[e.button], start: p, from: { x: view.x, y: view.y } };
    } else if (!boardReady) {
      return;
    } else if (e.button === 0 && e.shiftKey && objectUnder(p.x, p.y)) {
      startObjectDrag(e, objectUnder(p.x, p.y), p);
    } else if (e.button === 0 && activeTool === NOTE) {
      gesture = { type: 'place', id: e.pointerId, mask: 1, tool: activeTool, start: p, cursor: p };
    } else if (e.button === 2 || (e.button === 0 && activeTool === ERASER)) {
      gesture = { type: 'erase', id: e.pointerId, mask: BUTTON_BITS[e.button], snapshot: strokes, changed: false, cursor: p, first: true };
      eraseAt(gesture, p.x, p.y);
    } else if (e.button === 0 && (activeTool === NEATEN || activeTool === MATHS)) {
      gesture = { type: 'lasso', id: e.pointerId, mask: 1, tool: activeTool, pts: [p], cursor: p };
    } else if (e.button === 0) {
      startDraw(e, activeTool);
    } else {
      return;
    }
    e.preventDefault();
    try { liveCanvas.setPointerCapture(e.pointerId); } catch {}
    updateCursor();
    requestFrame();
  });

  liveCanvas.addEventListener('mousedown', (e) => { if (e.button === 1) e.preventDefault(); });

  liveCanvas.addEventListener('pointermove', (e) => {
    const g = gesture;
    if (!g || e.pointerId !== g.id) return;
    if ((e.buttons & g.mask) === 0) { endActive(); return; }
    if (g.type === 'pan') {
      view.x = g.from.x + e.clientX - g.start.x;
      view.y = g.from.y + e.clientY - g.start.y;
      requestRender();
      markViewDirty();
      return;
    }
    if (g.type === 'move') { g.free = e.altKey; dragObject(g, e.clientX, e.clientY); return; }
    if (g.type === 'place') { g.cursor = { x: e.clientX, y: e.clientY }; requestFrame(); return; }
    const coalesced = e.getCoalescedEvents ? e.getCoalescedEvents() : [];
    for (const ev of coalesced.length ? coalesced : [e]) {
      if (g.type === 'draw') {
        g.cursor.x = ev.clientX;
        g.cursor.y = ev.clientY;
        g.cursors.push({ x: ev.clientX, y: ev.clientY });
        if (g.cursors.length > CURSOR_HISTORY) g.cursors.shift();
        g.lastMoveT = ev.timeStamp;
        if (Math.hypot(ev.clientX - g.stillAnchor.x, ev.clientY - g.stillAnchor.y) > SNAP_STILL_PX) {
          g.stillAnchor = { x: ev.clientX, y: ev.clientY };
          g.stillSince = ev.timeStamp;
          g.snapTried = false;
        }
        if (ev.shiftKey || g.pen.straight) straighten(g);
        if (g.snap && (g.snap.name === 'line' || g.snap.name === 'arrow')) {
          g.snap = segmentToDots(g, g.snap.name, g.snap.paths[0].pts[0], { x: g.cursor.x - g.off.x, y: g.cursor.y - g.off.y });
        } else if (g.snap && Math.hypot(ev.clientX - g.snapAt.x, ev.clientY - g.snapAt.y) > SNAP_CANCEL_PX) {
          g.snap = null;
        }
        pull(g, ev.timeStamp);
      } else if (g.type === 'lasso') {
        const last = g.pts[g.pts.length - 1];
        if (Math.hypot(ev.clientX - last.x, ev.clientY - last.y) >= 3) g.pts.push({ x: ev.clientX, y: ev.clientY });
      } else {
        eraseAt(g, ev.clientX, ev.clientY);
      }
    }
    requestFrame();
  });

  function endGesture(e) {
    if (gesture && e.pointerId === gesture.id) endActive();
  }
  window.addEventListener('pointerup', endGesture);
  window.addEventListener('pointercancel', endGesture);
  window.addEventListener('blur', () => { endActive(); spaceHeld = false; clearArrows(); setShiftHeld(false); updateCursor(); });
  document.addEventListener('contextmenu', (e) => { if (!isTyping(e.target)) e.preventDefault(); });

  liveCanvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    const unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? innerHeight : 1;
    let dx = e.deltaX * unit, dy = e.deltaY * unit;
    if (e.ctrlKey || e.metaKey) {
      zoomAt(e.clientX, e.clientY, Math.exp(-dy * 0.002));
    } else {
      if (e.shiftKey && !dx) { dx = dy; dy = 0; }
      panBy(-dx, -dy);
    }
  }, { passive: false });

  window.addEventListener('wheel', (e) => { if (e.ctrlKey || e.metaKey) e.preventDefault(); }, { passive: false });

  function updateCursor() {
    const grip = gesture?.type === 'move' ? gesture : !gesture && shiftHeld ? objectHover : null;
    liveCanvas.style.cursor = grip ? (grip.corner < 0 ? 'move' : grip.corner % 2 ? 'nesw-resize' : 'nwse-resize')
      : gesture?.type === 'pan' ? 'grabbing' : spaceHeld ? 'grab' : activeTool === ERASER ? 'cell' : 'crosshair';
  }

  const isTyping = (el) => el && (el.tagName === 'INPUT' && el.type !== 'range' && el.type !== 'checkbox'
    || el.tagName === 'TEXTAREA' || el.isContentEditable);

  window.addEventListener('pointerdown', settleFinishing, true);
  window.addEventListener('keydown', (e) => {
    settleFinishing();
    if (isTyping(e.target)) return;
    if (e.key === 'Shift') setShiftHeld(true);
    if (e.ctrlKey || e.metaKey) {
      const key = e.key.toLowerCase();
      if (key === 'z' && !e.shiftKey) { e.preventDefault(); undo(); }
      else if ((key === 'z' && e.shiftKey) || key === 'y') { e.preventDefault(); redo(); }
      else if (key === '=' || key === '+') { e.preventDefault(); zoomCentre(1.25); }
      else if (key === '-') { e.preventDefault(); zoomCentre(0.8); }
      else if (key === '0') { e.preventDefault(); resetZoom(); }
      else if (key === 's') { e.preventDefault(); flushSave().then(() => { if (!saveFailed) notify('Saved'); }); }
      return;
    }
    if (ARROW_KEYS[e.key] && !e.altKey) { e.preventDefault(); arrowKey(e, true); return; }
    if (e.key === ' ' || ((e.key === 'w' || e.key === 'W') && !e.ctrlKey && !e.metaKey && !e.altKey)) {
      e.preventDefault();
      if (!spaceHeld) { spaceHeld = true; updateCursor(); }
      return;
    }
    if (e.key === 'Shift' && gesture?.type === 'draw') { straighten(gesture); requestFrame(); return; }
    if (e.altKey) return;
    if (e.repeat && e.key !== '[' && e.key !== ']') return;
    const keyed = [...SHOWN_PENS, ...TOOLS].find((t) => t.key === e.key.toUpperCase());
    if (keyed) selectTool(keyed);
    else if (e.key === 'b' || e.key === 'B') toggleDrawer();
    else if (e.key === 'i' || e.key === 'I') setNegative(!isNegative());
    else if (e.key === 's' || e.key === 'S') setFillShapes(!fillShapesOn);
    else if (e.key === '?') toggleHelp();
    else if (e.key === 'Delete' || e.key === 'Backspace') { if (deleteUnderPointer()) e.preventDefault(); }
    else if (e.key === 'l' || e.key === 'L') setSpotlight(!spotlightOn());
    else if ((e.key === '[' || e.key === ']') && spotlightOn()) resizeSpotlight(e.key === ']' ? 1.2 : 1 / 1.2);
    else if (e.key === 'Escape') { closePopovers(); closeDrawer(); }
  });
  window.addEventListener('keyup', (e) => {
    if (e.key === 'Shift') { setShiftHeld(false); return; }
    if (ARROW_KEYS[e.key]) { arrowKey(e, false); return; }
    if ((e.key !== ' ' && e.key !== 'w' && e.key !== 'W') || isTyping(e.target)) return;
    e.preventDefault();
    spaceHeld = false;
    updateCursor();
  });
  window.addEventListener('resize', resize);

  const $ = (id) => document.getElementById(id);
  const statusEl = $('status');
  const zoomLabel = $('zoom-label');
  const toolsEl = $('tools');
  const colorsEl = $('colors');
  const customColor = $('custom-color');
  const penPanel = $('pen-panel');
  const penSettingsBtn = $('pen-settings-btn');

  let noteTimer = null;
  function setStatus(text) { clearTimeout(noteTimer); statusEl.textContent = text; }
  function notify(text) {
    setStatus(text);
    noteTimer = setTimeout(() => { if (statusEl.textContent === text) statusEl.textContent = ''; }, 4000);
  }

  const icon = (name) => `<svg aria-hidden="true"><use href="#${name}"/></svg>`;
  const ICONS = {
    marker: icon('pen'),
    fine: icon('pencil'),
    pen: icon('pen'),
    highlighter: icon('highlighter'),
    nib: icon('pen-tool'),
    neaten: icon('wand-sparkles'),
    maths: icon('sigma'),
    eraser: icon('eraser'),
    note: icon('sticky-note'),
  };

  function toolButton(tool) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'tool';
    btn.dataset.tool = tool.id;
    btn.setAttribute('role', 'radio');
    btn.title = `${tool.name} (${tool.key})`;
    btn.setAttribute('aria-label', tool.name);
    btn.setAttribute('aria-keyshortcuts', tool.key);
    btn.innerHTML = `${ICONS[tool.id] || ICONS[tool.kind]}<kbd aria-hidden="true">${tool.key}</kbd>`;
    btn.addEventListener('click', () => {
      if (tool === activeTool && isPen(tool)) toggleSettings(tool);
      else if (tool === activeTool && (tool === MATHS || tool === NOTE)) toggleSettings(tool);
      else selectTool(tool);
    });
    btn.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      if (!isPen(tool) && tool !== ERASER && tool !== MATHS && tool !== NOTE) return;
      if (tool !== activeTool) selectTool(tool);
      toggleSettings(tool);
    });
    return btn;
  }
  for (const tool of [...SHOWN_PENS, ...TOOLS]) toolsEl.append(toolButton(tool));

  function selectTool(tool) {
    if (gesture?.type === 'draw') return;
    if (tool !== activeTool) Sounds.play('select');
    activeTool = tool;
    if (tool === MATHS && location.protocol !== 'file:') Maths.warm();
    if (isPen(tool)) {
      lastPen = tool;
      if (settingsTool && isPen(settingsTool)) settingsTool = tool;
    } else {
      closePopovers();
    }
    savePens();
    renderToolbar();
    updateCursor();
  }

  const toolGlide = document.createElement('span');
  toolGlide.className = 'tool-glide';
  toolGlide.setAttribute('aria-hidden', 'true');
  toolsEl.prepend(toolGlide);

  function renderToolbar() {
    for (const btn of toolsEl.querySelectorAll('.tool')) {
      const tool = toolById(btn.dataset.tool);
      btn.setAttribute('aria-checked', String(tool === activeTool));
      if (isPen(tool)) btn.style.setProperty('--nib', swatchFill(tool.color));
      if (tool === activeTool) {
        toolGlide.style.transform = `translateX(${btn.offsetLeft}px)`;
        if (!toolGlide.classList.contains('placed')) requestAnimationFrame(() => toolGlide.classList.add('placed'));
      }
    }
    const pen = isPen(activeTool) ? activeTool : null;
    if (pen) {
      const presets = [...swatches[swatchKind(pen)].map((c) => [c, COLOR_NAMES.get(c) || `Colour ${c}`]),
        ...(pen.kind === 'highlighter' ? [] : [[INVERT, 'Invert']])];
      const custom = !presets.some(([value]) => value === pen.color);
      customColor.parentElement.classList.toggle('active', custom);
      customColor.parentElement.style.setProperty('--custom', custom ? inkColor(pen.color) : 'transparent');
      while (colorsEl.children.length > presets.length) colorsEl.lastElementChild.remove();
      while (colorsEl.children.length < presets.length) {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'swatch';
        btn.setAttribute('role', 'radio');
        btn.addEventListener('click', () => setPenColor(btn.dataset.color));
        btn.addEventListener('contextmenu', (e) => {
          e.preventDefault();
          const list = isPen(activeTool) && swatches[swatchKind(activeTool)];
          if (!list || btn.dataset.color === INVERT || list.length < 2) return;
          list.splice(list.indexOf(btn.dataset.color), 1);
          saveSwatches();
          renderToolbar();
          notify('Colour removed. "Reset colours" in the pen\'s settings brings back the defaults.');
        });
        colorsEl.append(btn);
      }
      presets.forEach(([value, name], i) => {
        const btn = colorsEl.children[i];
        btn.dataset.color = value;
        btn.style.setProperty('--sw', swatchFill(value));
        btn.title = value === INVERT ? name : `${name} (right-click to remove)`;
        btn.setAttribute('aria-label', name);
        btn.setAttribute('aria-checked', String(value === pen.color));
      });
      if (pen.color !== INVERT) customColor.value = pen.color;
    }
    document.body.classList.toggle('erasing', !pen);
    renderPenPanel();
  }

  function setPenColor(value) {
    if (!isPen(activeTool)) return;
    activeTool.color = value;
    savePens();
    renderToolbar();
  }
  customColor.addEventListener('input', () => setPenColor(customColor.value));
  customColor.addEventListener('change', () => {
    if (!isPen(activeTool) || !HEX.test(customColor.value)) return;
    const list = swatches[swatchKind(activeTool)], c = customColor.value.toLowerCase();
    if (list.some((x) => x.toLowerCase() === c)) return;
    list.push(c);
    if (list.length > MAX_SWATCHES) list.shift();
    saveSwatches();
    setPenColor(c);
  });

  const ERASER_KEY = 'wb.eraserSize';
  let eraserRadius = prefs.get(ERASER_KEY, ERASER_RADIUS);
  if (!finite(eraserRadius) || eraserRadius < 1 || eraserRadius > 300) eraserRadius = ERASER_RADIUS;
  let settingsTool = null;

  const slidersEl = $('sliders');
  const showFill = (input) => input.style.setProperty('--fill', `${((input.value - input.min) / (input.max - input.min)) * 100}%`);
  const sliderInputs = {};

  function typeableValue(btn, { lo, hi, get, set }) {
    btn.addEventListener('click', (e) => {
      e.preventDefault();
      const box = document.createElement('input');
      box.type = 'number';
      box.className = 'slider-edit';
      Object.assign(box, { min: lo, max: hi, step: 'any', value: get() });
      box.setAttribute('aria-label', btn.getAttribute('aria-label'));
      let done = false;
      const finish = (keep) => {
        if (done) return;
        done = true;
        const n = Number(box.value);
        box.replaceWith(btn);
        if (keep && box.value.trim() !== '' && finite(n)) set(Math.min(hi, Math.max(lo, Math.round(n * 10) / 10)));
        btn.focus({ preventScroll: true });
      };
      box.addEventListener('keydown', (ev) => {
        ev.stopPropagation();
        if (ev.key === 'Enter') { ev.preventDefault(); finish(true); }
        else if (ev.key === 'Escape') { ev.preventDefault(); finish(false); }
      });
      box.addEventListener('keyup', (ev) => ev.stopPropagation());
      box.addEventListener('blur', () => finish(true));
      btn.replaceWith(box);
      box.focus();
      box.select();
    });
  }

  for (const s of SLIDERS) {
    const label = document.createElement('label');
    label.className = 'slider';
    label.innerHTML = '<div class="row"><span></span><button type="button" class="slider-value"></button></div><input type="range">';
    const name = label.querySelector('span'), value = label.querySelector('button');
    const input = label.querySelector('input');
    name.textContent = s.label;
    value.title = 'Click to type a value';
    value.setAttribute('aria-label', `${s.label}: type a value`);
    Object.assign(input, { min: s.min, max: s.max, step: s.step });
    const apply = (n) => {
      const pen = settingsTool;
      if (!pen || !isPen(pen)) return;
      pen[s.key] = n;
      savePens();
      if (s.reshape) reshapePen(pen);
      renderPenPanel();
      if (s.key === 'size') renderToolbar();
    };
    input.addEventListener('input', () => {
      const pen = settingsTool;
      if (!pen || !isPen(pen)) return;
      pen[s.key] = Number(input.value);
      value.textContent = s.fmt(pen[s.key]);
      showFill(input);
      savePens();
      if (s.reshape) reshapePen(pen);
    });
    typeableValue(value, { lo: s.lo, hi: s.hi, get: () => settingsTool?.[s.key] ?? '', set: apply });
    sliderInputs[s.key] = { input, value, fmt: s.fmt };
    slidersEl.append(label);
  }

  const eraserSlider = document.createElement('label');
  eraserSlider.className = 'slider';
  eraserSlider.innerHTML = '<div class="row"><span>Size</span><button type="button" class="slider-value" title="Click to type a value" aria-label="Eraser size: type a value"></button></div><input type="range" min="3" max="40" step="1">';
  const eraserInput = eraserSlider.querySelector('input'), eraserValue = eraserSlider.querySelector('button');
  typeableValue(eraserValue, { lo: 2, hi: 600, get: () => eraserRadius * 2, set: (d) => {
    eraserRadius = d / 2;
    prefs.set(ERASER_KEY, eraserRadius);
    renderPenPanel();
  } });
  eraserInput.addEventListener('input', () => {
    eraserRadius = Number(eraserInput.value);
    eraserValue.textContent = `${eraserRadius * 2} px`;
    showFill(eraserInput);
    prefs.set(ERASER_KEY, eraserRadius);
  });
  slidersEl.append(eraserSlider);

  const mathsChecks = document.createElement('div');
  mathsChecks.className = 'maths-settings';
  for (const [key, name, example] of MATHS_OPTIONS) {
    const label = document.createElement('label');
    label.className = 'check';
    label.innerHTML = '<span><span></span><small></small></span><input type="checkbox" role="switch">';
    label.querySelector('span span').textContent = name;
    label.querySelector('small').textContent = example;
    const input = label.querySelector('input');
    input.dataset.key = key;
    input.addEventListener('change', () => {
      mathsPrefs[key] = input.checked;
      prefs.set(MATHS_KEY, mathsPrefs);
      if (key === 'variables') requestRender();
    });
    mathsChecks.append(label);
  }
  const mathsNote = document.createElement('p');
  mathsNote.className = 'hint';
  mathsNote.textContent = 'For equations you write or edit from now on; answers and graphs already on the board stay.';
  mathsChecks.append(mathsNote);
  slidersEl.after(mathsChecks);

  function reshapePen(pen) {
    penVersion[pen.id]++;
    requestRender();
  }
  const reshapeActivePen = () => reshapePen(activeTool);

  const thicknessEl = $('thickness');
  function renderThickness(tool) {
    const presets = isPen(tool) ? THICKNESS_PRESETS[tool.id] || THICKNESS_PRESETS.marker : null;
    thicknessEl.hidden = !presets;
    if (!presets) return;
    while (thicknessEl.children.length < presets.length) {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.setAttribute('role', 'radio');
      btn.innerHTML = '<span></span>';
      btn.addEventListener('click', () => {
        const pen = settingsTool;
        if (!pen || !isPen(pen)) return;
        pen.size = Number(btn.dataset.size);
        savePens();
        renderPenPanel();
      });
      thicknessEl.append(btn);
    }
    const biggest = presets.at(-1);
    presets.forEach((size, i) => {
      const btn = thicknessEl.children[i];
      btn.dataset.size = size;
      btn.title = `${['Thin', 'Medium', 'Thick'][i]} (${size} px)`;
      btn.setAttribute('aria-label', btn.title);
      btn.setAttribute('aria-checked', String(tool.size === size));
      btn.firstChild.style.setProperty('--d', `${Math.round(4 + (14 * size) / biggest)}px`);
      btn.firstChild.style.background = tool.kind === 'highlighter' ? swatchFill(tool.color) : 'currentColor';
    });
  }

  const sharpEnds = $('sharp-ends');
  sharpEnds.addEventListener('change', () => {
    const pen = settingsTool;
    if (!pen || !isPen(pen)) return;
    const d = PEN_DEFAULTS.find((x) => x.id === pen.id) || {};
    pen.taperStart = sharpEnds.checked ? d.taperStart || SHARP_ENDS : 0;
    pen.taperEnd = sharpEnds.checked ? d.taperEnd || SHARP_ENDS : 0;
    savePens();
    reshapePen(pen);
  });

  const showString = $('show-string');
  showString.addEventListener('change', () => { showStringOn = showString.checked; savePens(); });

  function renderPenPanel() {
    const tool = settingsTool || (isPen(activeTool) ? activeTool : lastPen);
    const eraser = tool === ERASER, maths = tool === MATHS, note = tool === NOTE;
    $('pen-panel-title').textContent = maths ? 'Maths' : note ? 'Sticky notes' : tool.name;
    const icon = $('pen-panel-icon');
    icon.innerHTML = ICONS[tool.id] || ICONS[tool.kind] || '';
    icon.style.color = isPen(tool) ? swatchFill(tool.color) : '';
    for (const [key, s] of Object.entries(sliderInputs)) {
      const shown = isPen(tool) && tool[key] !== undefined;
      s.input.closest('.slider').hidden = !shown;
      if (!shown) continue;
      s.input.value = tool[key];
      s.value.textContent = s.fmt(tool[key]);
      showFill(s.input);
    }
    eraserSlider.hidden = !eraser;
    eraserInput.value = eraserRadius;
    eraserValue.textContent = `${eraserRadius * 2} px`;
    showFill(eraserInput);
    renderThickness(tool);
    sharpEnds.closest('.check').hidden = !isPen(tool) || tool.nibAngle !== undefined || tool.kind === 'highlighter';
    sharpEnds.checked = isPen(tool) && (tool.taperStart > 0 || tool.taperEnd > 0);
    showString.closest('.check').hidden = !isPen(tool);
    showString.checked = showStringOn;
    straightLines.closest('.check').hidden = !isPen(tool) || tool.straight === undefined;
    straightLines.checked = !!tool.straight;
    eraseHighlight.closest('.check').hidden = !eraser;
    eraseHighlight.checked = eraseHighlightOnly;
    mathsChecks.hidden = !maths;
    for (const input of mathsChecks.querySelectorAll('input')) input.checked = mathsPrefs[input.dataset.key];
    noteColorsEl.hidden = !note;
    for (const btn of noteColorsEl.children) btn.setAttribute('aria-checked', String(btn.dataset.color === noteColor));
    $('reset-pen').hidden = note;
    $('reset-pen').textContent = eraser ? 'Reset the eraser' : maths ? 'Turn all on' : 'Reset this pen';
    $('reset-colors').hidden = !isPen(tool);
  }

  const straightLines = $('straight-lines');
  straightLines.addEventListener('change', () => {
    const pen = settingsTool;
    if (!pen || !isPen(pen) || pen.straight === undefined) return;
    pen.straight = straightLines.checked;
    savePens();
  });

  const ERASE_HL_KEY = 'wb.eraseHighlightOnly';
  let eraseHighlightOnly = prefs.get(ERASE_HL_KEY, false) === true;
  const eraseHighlight = $('erase-highlight');
  eraseHighlight.addEventListener('change', () => {
    eraseHighlightOnly = eraseHighlight.checked;
    prefs.set(ERASE_HL_KEY, eraseHighlightOnly);
  });

  const noteColorsEl = $('note-colors');
  for (const [color, name] of NOTE_COLORS) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'swatch';
    btn.setAttribute('role', 'radio');
    btn.dataset.color = color;
    btn.title = name;
    btn.setAttribute('aria-label', name);
    btn.style.setProperty('--sw', color);
    btn.addEventListener('click', () => {
      noteColor = color;
      prefs.set(NOTE_COLOR_KEY, noteColor);
      renderPenPanel();
    });
    noteColorsEl.append(btn);
  }

  $('reset-colors').addEventListener('click', () => {
    const tool = settingsTool;
    if (!tool || !isPen(tool)) return;
    const kind = swatchKind(tool);
    swatches[kind] = [...DEFAULT_SWATCHES[kind]];
    saveSwatches();
    renderToolbar();
  });

  $('reset-pen').addEventListener('click', () => {
    const tool = settingsTool;
    if (tool === ERASER) {
      eraserRadius = ERASER_RADIUS;
      prefs.set(ERASER_KEY, eraserRadius);
      eraseHighlightOnly = false;
      prefs.set(ERASE_HL_KEY, false);
    } else if (tool === MATHS) {
      for (const [key] of MATHS_OPTIONS) mathsPrefs[key] = true;
      prefs.set(MATHS_KEY, mathsPrefs);
      requestRender();
    } else if (tool && isPen(tool)) {
      copyFields(tool, PEN_DEFAULTS.find((d) => d.id === tool.id));
      savePens();
      renderToolbar();
      reshapePen(tool);
    }
    renderPenPanel();
  });

  function toggleSettings(tool, anchor = toolsEl.querySelector(`[data-tool="${tool.id}"]`)) {
    if (!isPen(tool) && tool !== ERASER && tool !== MATHS && tool !== NOTE) return;
    if (!penPanel.hidden && settingsTool === tool) { closePopovers(); return; }
    settingsTool = tool;
    renderPenPanel();
    const top = Math.round($('toolbar').getBoundingClientRect().bottom + 8);
    const half = (parseFloat(getComputedStyle(penPanel).width) || 290) / 2, b = anchor?.getBoundingClientRect();
    const centre = b ? b.left + b.width / 2 : innerWidth / 2;
    penPanel.style.left = `${Math.round(Math.min(innerWidth - half - 8, Math.max(half + 8, centre)))}px`;
    penPanel.style.top = `${top}px`;
    penPanel.style.maxHeight = `calc(100% - ${top + 16}px)`;
    penPanel.hidden = false;
    penSettingsBtn.setAttribute('aria-expanded', String(isPen(tool)));
  }
  const togglePenPanel = () => toggleSettings(isPen(activeTool) ? activeTool : lastPen, penSettingsBtn);
  penSettingsBtn.addEventListener('click', togglePenPanel);

  function closePopovers() {
    penPanel.hidden = true;
    penSettingsBtn.setAttribute('aria-expanded', 'false');
    closeHelp();
  }

  const soundBtn = $('sound-btn');
  function renderSoundButton() {
    const on = Sounds.isOn();
    soundBtn.setAttribute('aria-pressed', String(on));
    soundBtn.title = on ? 'Sounds on (click to mute)' : 'Sounds off (click to turn on)';
    soundBtn.querySelector('use').setAttribute('href', on ? '#volume-2' : '#volume-x');
  }
  soundBtn.addEventListener('click', () => {
    Sounds.setOn(!Sounds.isOn());
    renderSoundButton();
  });
  renderSoundButton();

  const helpPanel = $('help-panel');
  const helpBtn = $('help-btn');
  function closeHelp() {
    if (helpPanel.hidden) return;
    const hadFocus = helpPanel.contains(document.activeElement);
    helpPanel.hidden = true;
    helpBtn.setAttribute('aria-expanded', 'false');
    if (hadFocus) helpBtn.focus({ preventScroll: true });
  }
  function toggleHelp() {
    if (!helpPanel.hidden) { closeHelp(); return; }
    penPanel.hidden = true;
    penSettingsBtn.setAttribute('aria-expanded', 'false');
    helpPanel.hidden = false;
    helpBtn.setAttribute('aria-expanded', 'true');
    $('close-help').focus({ preventScroll: true });
  }
  helpBtn.addEventListener('click', toggleHelp);
  $('close-help').addEventListener('click', closeHelp);

  const NEGATIVE_KEY = 'wb.negative';
  const negativeBtn = $('negative');
  function setNegative(on) {
    negativeOn = on;
    document.body.classList.toggle('negative', on);
    renderToolbar();
    requestRender();
    negativeBtn.setAttribute('aria-pressed', String(on));
    prefs.set(NEGATIVE_KEY, on);
  }
  const isNegative = () => document.body.classList.contains('negative');
  negativeBtn.addEventListener('click', () => setNegative(!isNegative()));
  setNegative(prefs.get(NEGATIVE_KEY, false));

  const spotlight = $('spotlight');
  const spotlightBtn = $('spotlight-btn');
  let spotRadius = 140;
  function setSpotlight(on) {
    if (on && pointerAt) {
      spotlight.style.setProperty('--sx', `${pointerAt.x}px`);
      spotlight.style.setProperty('--sy', `${pointerAt.y}px`);
    }
    spotlight.hidden = !on;
    spotlightBtn.setAttribute('aria-pressed', String(on));
  }
  const spotlightOn = () => !spotlight.hidden;
  function resizeSpotlight(factor) {
    spotRadius = Math.max(40, Math.min(600, spotRadius * factor));
    spotlight.style.setProperty('--sr', `${Math.round(spotRadius)}px`);
  }
  window.addEventListener('pointermove', (e) => {
    if (spotlight.hidden) return;
    spotlight.style.setProperty('--sx', `${e.clientX}px`);
    spotlight.style.setProperty('--sy', `${e.clientY}px`);
  });
  spotlightBtn.addEventListener('click', () => setSpotlight(!spotlightOn()));

  const FILL_KEY = 'wb.fillShapes';
  const fillBtn = $('fill-shapes');
  let fillShapesOn = false;
  function setFillShapes(on) {
    fillShapesOn = on;
    fillBtn.setAttribute('aria-pressed', String(on));
    prefs.set(FILL_KEY, on);
    requestFrame();
  }
  fillBtn.addEventListener('click', () => setFillShapes(!fillShapesOn));
  setFillShapes(prefs.get(FILL_KEY, false));

  $('undo').addEventListener('click', undo);
  $('redo').addEventListener('click', redo);
  $('zoom-in').addEventListener('click', () => zoomCentre(1.25));
  $('zoom-out').addEventListener('click', () => zoomCentre(0.8));
  zoomLabel.addEventListener('click', resetZoom);
  $('zoom-fit').addEventListener('click', fitToContent);

  const drawer = $('drawer');
  const boardList = $('board-list');

  function openDrawer() {
    drawer.hidden = false;
    $('boards-btn').setAttribute('aria-expanded', 'true');
    renderBoardList();
    (drawer.querySelector('.board-item.current .board-open') || $('new-board')).focus({ preventScroll: true });
  }
  function closeDrawer() {
    if (drawer.hidden) return;
    const hadFocus = drawer.contains(document.activeElement);
    drawer.hidden = true;
    $('boards-btn').setAttribute('aria-expanded', 'false');
    if (hadFocus) $('boards-btn').focus({ preventScroll: true });
  }
  function toggleDrawer() { if (drawer.hidden) openDrawer(); else closeDrawer(); }
  $('boards-btn').addEventListener('click', toggleDrawer);
  $('close-drawer').addEventListener('click', closeDrawer);
  $('new-board').addEventListener('click', newBoard);

  function renderBoardTitle() {
    document.title = board ? `${board.name} – Mathboard` : 'Mathboard';
  }

  const ago = (t) => {
    const s = (Date.now() - t) / 1000;
    if (s < 60) return 'just now';
    if (s < 3600) return `${Math.floor(s / 60)} min ago`;
    if (s < 86400) return `${Math.floor(s / 3600)} h ago`;
    return new Date(t).toLocaleDateString();
  };

  const paperTemplatesEl = $('paper-templates'), paperColorsEl = $('paper-colors');
  function paperButton(parent, className, label, onPick) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = className;
    btn.setAttribute('role', 'radio');
    btn.title = label;
    btn.setAttribute('aria-label', label);
    btn.addEventListener('click', onPick);
    parent.append(btn);
    return btn;
  }
  for (const [template, label] of PAPER_TEMPLATES) {
    const btn = paperButton(paperTemplatesEl, `paper-template paper-${template}`, label, () => setPaper({ template }));
    btn.dataset.template = template;
    btn.innerHTML = `<span class="paper-sample" aria-hidden="true"></span><span>${label}</span>`;
  }
  for (const [color, label] of PAPER_COLORS) {
    const btn = paperButton(paperColorsEl, 'swatch', label, () => setPaper({ color }));
    btn.dataset.color = color;
    btn.style.setProperty('--sw', color);
  }
  function renderPaperPicker() {
    const paper = paperOf(board);
    paperTemplatesEl.style.setProperty('--paper-sample', paper.color);
    for (const btn of paperTemplatesEl.children) btn.setAttribute('aria-checked', String(btn.dataset.template === paper.template));
    for (const btn of paperColorsEl.children) btn.setAttribute('aria-checked', String(btn.dataset.color === paper.color));
  }
  function setPaper(change) {
    if (!board || !boardReady) return;
    board.paper = { ...paperOf(board), ...change };
    viewDirty = true;
    flushSave();
    Sounds.play('select');
    renderBackground();
    renderPaperPicker();
  }

  function renderBoardList() {
    if (drawer.hidden) return;
    renderPaperPicker();
    boardList.replaceChildren();
    for (const meta of [...boards].sort((a, b) => b.updated - a.updated)) {
      const li = document.createElement('li');
      li.className = 'board-item';
      if (meta === board) li.classList.add('current');
      const open = document.createElement('button');
      open.type = 'button';
      open.className = 'board-open';
      open.innerHTML = '<span class="board-name"></span><span class="board-date"></span>';
      open.querySelector('.board-name').textContent = meta.name;
      open.querySelector('.board-date').textContent = ago(meta.updated);
      open.addEventListener('click', () => { if (meta !== board) openBoard(meta.id); closeDrawer(); });
      const rename = document.createElement('button');
      rename.type = 'button';
      rename.className = 'icon-btn';
      rename.title = 'Rename';
      rename.setAttribute('aria-label', `Rename ${meta.name}`);
      rename.innerHTML = icon('pencil');
      rename.addEventListener('click', () => startRename(li, meta));
      const del = document.createElement('button');
      del.type = 'button';
      del.className = 'icon-btn danger';
      del.title = 'Delete';
      del.setAttribute('aria-label', `Delete ${meta.name}`);
      del.innerHTML = icon('trash-2');
      del.addEventListener('click', () => deleteBoard(meta));
      li.append(open, rename, del);
      boardList.append(li);
    }
  }

  function startRename(li, meta) {
    const input = document.createElement('input');
    input.type = 'text';
    input.className = 'rename';
    input.value = meta.name;
    input.maxLength = 80;
    input.setAttribute('aria-label', 'Board name');
    li.replaceChildren(input);
    input.focus();
    input.select();
    let done = false;
    const finish = (save) => {
      if (done) return;
      done = true;
      if (save) renameBoard(meta, input.value);
      renderBoardList();
    };
    input.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') finish(true);
      else if (e.key === 'Escape') { e.stopPropagation(); finish(false); }
    });
    input.addEventListener('blur', () => finish(true));
  }

  $('clear-board').addEventListener('click', () => {
    if (!boardReady || !strokes.length) return;
    if (!confirm(`Clear everything on "${board.name}"? You can undo with Ctrl+Z until you switch boards or reload.`)) return;
    commit([]);
    requestRender();
    closeDrawer();
    notify('Board cleared. Press Ctrl+Z to undo.');
  });

  let pointerAt = null;
  liveCanvas.addEventListener('pointermove', (e) => {
    pointerAt = { x: e.clientX, y: e.clientY };
    if (e.shiftKey !== shiftHeld) setShiftHeld(e.shiftKey);
    else if (shiftHeld) refreshObjectHover();
  });
  liveCanvas.addEventListener('pointerleave', () => { pointerAt = null; refreshObjectHover(); });

  const isClosedShape = (st) => st.kind === 'shape' && st.paths[0]?.closed && !st.link;

  function boxCorners(b) {
    const a = { x: b.x * view.z + view.x, y: b.y * view.z + view.y };
    const c = { x: a.x + b.w * view.z, y: a.y + b.h * view.z };
    return [{ x: a.x, y: a.y }, { x: c.x, y: a.y }, { x: c.x, y: c.y }, { x: a.x, y: c.y }];
  }

  const shapeOutline = (st) => st.paths[0].pts.map((p) => ({ x: p.x / st.z, y: p.y / st.z }));

  function objectUnder(sx, sy) {
    if (!boardReady) return null;
    const w = screenToWorld(sx, sy), ordered = inLayerOrder(strokes);
    for (let i = ordered.length - 1; i >= 0; i--) {
      const st = ordered[i];
      if (isBox(st)) {
        const c = boxCorners(st);
        const corner = c.findIndex((q) => Math.abs(sx - q.x) <= GRIP_PX && Math.abs(sy - q.y) <= GRIP_PX);
        if (corner >= 0) return { obj: st, corner };
        if (sx >= c[0].x && sx <= c[2].x && sy >= c[0].y && sy <= c[2].y) return { obj: st, corner: -1 };
      } else if (isClosedShape(st) && inPolygon(w, shapeOutline(st))) {
        return { obj: st, corner: -1 };
      }
    }
    return null;
  }

  function refreshObjectHover() {
    const next = shiftHeld && pointerAt && !gesture ? objectUnder(pointerAt.x, pointerAt.y) : null;
    if (next?.obj === objectHover?.obj && next?.corner === objectHover?.corner) return;
    objectHover = next;
    updateCursor();
    drawLive();
  }

  function setShiftHeld(on) {
    shiftHeld = on;
    refreshObjectHover();
  }

  function drawObjectFrame(obj) {
    liveCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    liveCtx.strokeStyle = 'rgba(29, 95, 209, 0.8)';
    liveCtx.fillStyle = '#ffffff';
    liveCtx.lineWidth = 1.5;
    if (!isBox(obj)) {
      const b = boundsOf(obj);
      const c = boxCorners({ x: b.minX, y: b.minY, w: b.maxX - b.minX, h: b.maxY - b.minY });
      liveCtx.setLineDash([4, 4]);
      liveCtx.strokeRect(c[0].x, c[0].y, c[2].x - c[0].x, c[2].y - c[0].y);
      liveCtx.setLineDash([]);
      return;
    }
    const c = boxCorners(obj);
    liveCtx.strokeRect(c[0].x, c[0].y, c[2].x - c[0].x, c[2].y - c[0].y);
    for (const q of c) {
      liveCtx.fillRect(q.x - 4, q.y - 4, 8, 8);
      liveCtx.strokeRect(q.x - 4, q.y - 4, 8, 8);
    }
  }

  function movedMark(st, dx, dy) {
    const shift = (p) => ({ ...p, x: p.x + dx * st.z, y: p.y + dy * st.z });
    const copy = stripCache(st);
    if (st.kind === 'shape') copy.paths = st.paths.map((p) => ({ closed: p.closed, pts: p.pts.map(shift) }));
    else copy.pts = st.pts.map(shift);
    return copy;
  }

  function startObjectDrag(e, { obj, corner }, p) {
    const copy = obj.kind === 'image' || obj.kind === 'equation' ? { ...stripCache(obj), _img: obj._img, _imgColor: obj._imgColor } : stripCache(obj);
    const nb = boundsOf(obj);
    const carried = obj.kind === 'note'
      ? strokes.filter((st) => isMark(st) && !st.link && within(boundsOf(st), nb)).map((orig) => ({ orig, copy: orig }))
      : [];
    gesture = { type: 'move', id: e.pointerId, mask: 1, snapshot: strokes, obj: copy, orig: obj, corner, start: p, moved: false, carried };
    strokes = strokes.map((st) => (st === obj ? copy : st));
    objectHover = null;
  }

  function snapToNoteCentres(g, dx, dy) {
    const b = boundsOf(g.orig), cx = (b.minX + b.maxX) / 2 + dx, cy = (b.minY + b.maxY) / 2 + dy;
    const a = screenToWorld(0, 0), z = screenToWorld(innerWidth, innerHeight);
    let best = { x: CENTRE_SNAP_PX / view.z, y: CENTRE_SNAP_PX / view.z }, snapX = null, snapY = null;
    for (const n of strokes) {
      if (n.kind !== 'note' || n === g.obj || n === g.orig || (g.orig.id && n.id === g.orig.id)) continue;
      if (n.x > z.x || n.x + n.w < a.x || n.y > z.y || n.y + n.h < a.y) continue;
      const nx = n.x + n.w / 2, ny = n.y + n.h / 2;
      if (Math.abs(nx - cx) < best.x) { best.x = Math.abs(nx - cx); snapX = { note: n, at: nx }; }
      if (Math.abs(ny - cy) < best.y) { best.y = Math.abs(ny - cy); snapY = { note: n, at: ny }; }
    }
    if (snapX) { dx += snapX.at - cx; g.guides.push({ axis: 'x', ...snapX }); }
    if (snapY) { dy += snapY.at - cy; g.guides.push({ axis: 'y', ...snapY }); }
    return { dx, dy };
  }

  function drawGuide(guide, obj) {
    const n = guide.note, b = boundsOf(obj);
    liveCtx.setTransform(dpr * view.z, 0, 0, dpr * view.z, dpr * view.x, dpr * view.y);
    liveCtx.strokeStyle = 'rgba(232, 62, 140, 0.9)';
    liveCtx.lineWidth = 1 / view.z;
    liveCtx.setLineDash([6 / view.z, 4 / view.z]);
    liveCtx.beginPath();
    if (guide.axis === 'x') {
      liveCtx.moveTo(guide.at, Math.min(n.y, b.minY) - 12 / view.z);
      liveCtx.lineTo(guide.at, Math.max(n.y + n.h, b.maxY) + 12 / view.z);
    } else {
      liveCtx.moveTo(Math.min(n.x, b.minX) - 12 / view.z, guide.at);
      liveCtx.lineTo(Math.max(n.x + n.w, b.maxX) + 12 / view.z, guide.at);
    }
    liveCtx.stroke();
    liveCtx.setLineDash([]);
  }

  function dragObject(g, sx, sy) {
    if (!g.moved && Math.hypot(sx - g.start.x, sy - g.start.y) < 2) return;
    g.moved = true;
    let dx = (sx - g.start.x) / view.z, dy = (sy - g.start.y) / view.z;
    const f = g.orig;
    g.guides = [];
    if (g.corner < 0 && !g.free) ({ dx, dy } = snapToNoteCentres(g, dx, dy));
    let next;
    if (!isBox(f)) {
      next = { ...movedMark(f, dx, dy), id: f.id };
    } else if (g.corner < 0) {
      next = { ...g.obj, x: f.x + dx, y: f.y + dy };
    } else {
      next = { ...g.obj, ...resizedBox(f, g.corner, dx, dy) };
    }
    delete next._bounds;
    const moveX = isBox(f) ? next.x - f.x : dx, moveY = isBox(f) ? next.y - f.y : dy;
    const replace = new Map([[g.obj, next]]);
    g.obj = next;
    for (const c of g.carried) {
      const moved = movedMark(c.orig, g.corner < 0 ? moveX : 0, g.corner < 0 ? moveY : 0);
      if (c.orig.id) moved.id = c.orig.id;
      replace.set(c.copy, moved);
      c.copy = moved;
    }
    strokes = strokes.map((st) => replace.get(st) || st);
    const ids = new Set([next.id, ...g.carried.map((c) => c.copy.id)].filter(Boolean));
    if (ids.size) strokes = followConnectors(strokes, ids);
    requestRender();
    requestFrame();
  }

  function resizedBox(f, corner, dx, dy) {
    const right = corner === 1 || corner === 2, down = corner >= 2;
    const ax = right ? f.x : f.x + f.w, ay = down ? f.y : f.y + f.h;
    const px = (right ? f.x + f.w : f.x) + dx, py = (down ? f.y + f.h : f.y) + dy;
    const min = MIN_PICTURE_PX / view.z;
    let w, h;
    if (f.kind === 'image' || f.kind === 'equation') {
      const scale = Math.max(min / Math.min(f.w, f.h), ((right ? px - ax : ax - px) / f.w + (down ? py - ay : ay - py) / f.h) / 2);
      w = f.w * scale; h = f.h * scale;
    } else {
      w = Math.max(min * 3, right ? px - ax : ax - px);
      h = Math.max(min * 2, down ? py - ay : ay - py);
    }
    return { w, h, x: right ? ax : ax - w, y: down ? ay : ay - h };
  }

  function finishObjectDrag(g) {
    if (g.moved) commit(strokes, g.snapshot);
    else strokes = g.snapshot;
    requestRender();
    refreshObjectHover();
  }

  function deleteUnderPointer() {
    const hit = pointerAt && !gesture && objectUnder(pointerAt.x, pointerAt.y);
    if (!hit) return false;
    commit(strokes.filter((st) => st !== hit.obj));
    requestRender();
    refreshObjectHover();
    const what = { image: 'Picture', note: 'Note', equation: 'Equation', graph: 'Graph' }[hit.obj.kind] || 'Shape';
    notify(`${what} removed. Press Ctrl+Z to undo.`);
    return true;
  }

  const centreOf = (st) => { const b = boundsOf(st); return { x: (b.minX + b.maxX) / 2, y: (b.minY + b.maxY) / 2 }; };

  function outlineOf(st) {
    if (isBox(st)) return [{ x: st.x, y: st.y }, { x: st.x + st.w, y: st.y }, { x: st.x + st.w, y: st.y + st.h }, { x: st.x, y: st.y + st.h }];
    return shapeOutline(st);
  }

  function exitPoint(st, from, to) {
    const poly = outlineOf(st);
    let best = null;
    const rx = to.x - from.x, ry = to.y - from.y;
    for (let i = 0; i < poly.length; i++) {
      const a = poly[i], b = poly[(i + 1) % poly.length];
      const sx = b.x - a.x, sy = b.y - a.y, den = rx * sy - ry * sx;
      if (Math.abs(den) < 1e-9) continue;
      const t = ((a.x - from.x) * sy - (a.y - from.y) * sx) / den;
      const u = ((a.x - from.x) * ry - (a.y - from.y) * rx) / den;
      if (t > 0 && u >= 0 && u <= 1 && (!best || t < best)) best = t;
    }
    return best === null ? from : { x: from.x + rx * best, y: from.y + ry * best };
  }

  function attachAt(w) {
    const reach = ATTACH_PX / view.z;
    for (let i = strokes.length - 1; i >= 0; i--) {
      const st = strokes[i];
      if (!isBox(st) && !isClosedShape(st)) continue;
      const b = boundsOf(st);
      if (w.x < b.minX - reach || w.x > b.maxX + reach || w.y < b.minY - reach || w.y > b.maxY + reach) continue;
      if (isBox(st) || inPolygon(w, shapeOutline(st)) || shapeOutline(st).some((p, k, o) => distToSegment(w.x, w.y, p, o[(k + 1) % o.length]) <= reach)) return st;
    }
    return null;
  }

  function attachConnector(st) {
    const ends = [st.paths[0].pts[0], st.paths[0].pts.at(-1)].map((p) => ({ x: p.x / st.z, y: p.y / st.z }));
    const [ta, tb] = ends.map(attachAt);
    if ((!ta && !tb) || ta === tb) return st;
    for (const t of [ta, tb]) if (t && !t.id) t.id = objectId();
    const link = { a: ta?.id || null, b: tb && tb !== ta ? tb.id : null };
    if (!link.a && !link.b) return st;
    return rebuiltConnector({ ...st, link }, new Map(strokes.filter((x) => x.id).map((x) => [x.id, x])));
  }

  function rebuiltConnector(c, byId) {
    const p0 = c.paths[0].pts[0], p1 = c.paths[0].pts.at(-1);
    let A = { x: p0.x / c.z, y: p0.y / c.z }, B = { x: p1.x / c.z, y: p1.y / c.z };
    const oa = c.link.a && byId.get(c.link.a), ob = c.link.b && byId.get(c.link.b);
    const ca = oa ? centreOf(oa) : A, cb = ob ? centreOf(ob) : B;
    if (oa) A = exitPoint(oa, ca, cb);
    if (ob) B = exitPoint(ob, cb, ca);
    const len = Math.hypot(B.x - A.x, B.y - A.y);
    if (len > 3 * CONNECTOR_GAP) {
      const ux = (B.x - A.x) / len, uy = (B.y - A.y) / len;
      if (oa) A = { x: A.x + ux * CONNECTOR_GAP, y: A.y + uy * CONNECTOR_GAP };
      if (ob) B = { x: B.x - ux * CONNECTOR_GAP, y: B.y - uy * CONNECTOR_GAP };
    }
    const seg = Shapes.segment(c.name, { x: A.x * c.z, y: A.y * c.z }, { x: B.x * c.z, y: B.y * c.z }, false);
    return { ...stripCache(c), paths: seg.paths };
  }

  function followConnectors(list, ids) {
    const byId = new Map(list.filter((x) => x.id).map((x) => [x.id, x]));
    return list.map((st) => (st.link && (ids.has(st.link.a) || ids.has(st.link.b)) ? rebuiltConnector(st, byId) : st));
  }

  function placeRect(g) {
    const w = Math.abs(g.cursor.x - g.start.x), h = Math.abs(g.cursor.y - g.start.y);
    if (w < 8 && h < 8) {
      return { x: g.start.x - NOTE_SIZE / 2, y: g.start.y - NOTE_SIZE / 2, w: NOTE_SIZE, h: NOTE_SIZE };
    }
    return { x: Math.min(g.start.x, g.cursor.x), y: Math.min(g.start.y, g.cursor.y), w, h };
  }

  function finishPlace(g) {
    const r = placeRect(g), w = screenToWorld(r.x, r.y);
    const box = { id: objectId(), x: w.x, y: w.y, w: r.w / view.z, h: r.h / view.z };
    const st = { kind: 'note', ...box, color: noteColor };
    commit([...strokes, st]);
    requestRender();
    selectTool(lastPen);
  }

  async function addImage(file, sx, sy) {
    if (!boardReady) return;
    const target = board;
    let bitmap;
    try { bitmap = await createImageBitmap(file); } catch { notify("Couldn't read that picture."); return; }
    const shrink = Math.min(1, MAX_IMAGE_PX / Math.max(bitmap.width, bitmap.height));
    const canvas = document.createElement('canvas');
    canvas.width = Math.max(1, Math.round(bitmap.width * shrink));
    canvas.height = Math.max(1, Math.round(bitmap.height * shrink));
    canvas.getContext('2d').drawImage(bitmap, 0, 0, canvas.width, canvas.height);
    bitmap.close();
    const src = file.type === 'image/jpeg' ? canvas.toDataURL('image/jpeg', 0.9) : canvas.toDataURL('image/png');
    let w = canvas.width / shrink / dpr, h = canvas.height / shrink / dpr;
    const fit = Math.min(1, (innerWidth * 0.8) / w, (innerHeight * 0.8) / h);
    w = (w * fit) / view.z;
    h = (h * fit) / view.z;
    const c = screenToWorld(sx, sy);
    if (!boardReady || board !== target) return;
    commit([...strokes, { kind: 'image', x: c.x - w / 2, y: c.y - h / 2, w, h, src }]);
    requestRender();
    notify('Picture added. Shift+drag to move it, or a corner to resize. Right-click it, away from ink, to remove it.');
  }

  const imageFiles = (list) => [...(list || [])].filter((f) => f.type.startsWith('image/'));

  window.addEventListener('paste', (e) => {
    if (isTyping(e.target)) return;
    const files = imageFiles(e.clipboardData?.files);
    if (!files.length) return;
    e.preventDefault();
    const at = pointerAt || { x: innerWidth / 2, y: innerHeight / 2 };
    files.forEach((f, i) => addImage(f, at.x + i * 24, at.y + i * 24));
  });

  window.addEventListener('dragover', (e) => {
    if ([...(e.dataTransfer?.items || [])].some((it) => it.kind === 'file')) e.preventDefault();
  });
  window.addEventListener('drop', (e) => {
    const files = imageFiles(e.dataTransfer?.files);
    if (!e.dataTransfer?.files?.length) return;
    e.preventDefault();
    files.forEach((f, i) => addImage(f, e.clientX + i * 24, e.clientY + i * 24));
  });

  function download(blob, filename) {
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 10000);
  }

  const fileSafe = (name) => name.replace(/[\\/:*?"<>|]+/g, '_').trim() || 'board';
  const today = () => new Date().toISOString().slice(0, 10);

  $('export-png').addEventListener('click', async () => {
    if (!boardReady || !strokes.length) { notify('Nothing to export on this board yet.'); return; }
    const pics = strokes.filter((st) => st.kind === 'image');
    await Promise.all(pics.map((st) => imageOf(st).decode().catch(() => {})));
    if (strokes.some((st) => st.kind === 'graph')) await Algebra.load().catch(() => {});
    collectNotes();
    const equations = strokes.filter((st) => st.kind === 'equation');
    await Promise.all(equations.map(async (st) => {
      const img = equationImage(st);
      await Maths.typeset(st.tex).catch(() => {});
      await img.decode().catch(() => {});
    }));
    const all = strokes.map(boundsOf), pad = 40;
    const minX = Math.min(...all.map((b) => b.minX)) - pad, maxX = Math.max(...all.map((b) => b.maxX)) + pad;
    const minY = Math.min(...all.map((b) => b.minY)) - pad, maxY = Math.max(...all.map((b) => b.maxY)) + pad;
    const scale = Math.min(2, 8000 / (maxX - minX), 8000 / (maxY - minY));
    const canvas = document.createElement('canvas');
    canvas.width = Math.ceil((maxX - minX) * scale);
    canvas.height = Math.ceil((maxY - minY) * scale);
    const ctx = canvas.getContext('2d');
    const negative = isNegative();
    ctx.fillStyle = negative ? '#111214' : paperOf(board).color;
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    const toPage = [scale, 0, 0, scale, -minX * scale, -minY * scale];
    ctx.setTransform(...toPage);
    collectNotes();
    for (const st of inLayerOrder(strokes)) {
      if (st.kind === 'image') paintImage(ctx, st);
      else if (st.kind === 'note') paintNote(ctx, st);
      else if (st.kind === 'equation') paintEquation(ctx, st);
      else if (st.kind === 'graph') paintGraph(ctx, st);
    }
    const hl = document.createElement('canvas');
    hl.width = canvas.width;
    hl.height = canvas.height;
    const hlLayer = hl.getContext('2d');
    flatHighlight.add(hlLayer);
    hlLayer.setTransform(...toPage);
    for (const st of strokes) if (isMark(st) && st.hl && st.color !== INVERT) paint(hlLayer, st, geometryOf(st), st.size / st.z);
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.globalAlpha = HIGHLIGHT_ALPHA;
    ctx.drawImage(hl, 0, 0);
    ctx.globalAlpha = 1;
    ctx.setTransform(...toPage);
    for (const st of strokes) if (isMark(st) && !st.hl && st.color !== INVERT) paint(ctx, st, geometryOf(st), st.size / st.z);
    ctx.globalCompositeOperation = 'difference';
    for (const st of strokes) if (isMark(st) && st.color === INVERT) paint(ctx, st, geometryOf(st), st.size / st.z);
    ctx.globalCompositeOperation = 'source-over';
    canvas.toBlob((blob) => {
      if (blob) download(blob, `${fileSafe(board.name)}.png`);
      else setStatus("Couldn't create the image (the board may be too large).");
    }, 'image/png');
  });

  $('export-backup').addEventListener('click', async () => {
    try {
      await flushSave();
      const all = [];
      for (const meta of boards) all.push({ meta, strokes: await store.load(meta.id) });
      const data = { app: 'whiteboard', version: 1, exported: new Date().toISOString(), boards: all };
      download(new Blob([JSON.stringify(data)], { type: 'application/json' }), `mathboard-backup-${today()}.json`);
    } catch (err) {
      setStatus(`Couldn't export the backup${why(err)}.`);
    }
  });

  const importInput = $('import-input');
  $('import-backup').addEventListener('click', () => importInput.click());
  importInput.addEventListener('change', async () => {
    const file = importInput.files[0];
    importInput.value = '';
    if (!file) return;
    let data;
    try { data = JSON.parse(await file.text()); } catch { setStatus("That file isn't a Mathboard backup."); return; }
    if (!data || data.app !== 'whiteboard' || !Array.isArray(data.boards)) { setStatus("That file isn't a Mathboard backup."); return; }
    let added = 0, skipped = 0;
    for (const b of data.boards) {
      const name = typeof b?.meta?.name === 'string' && b.meta.name.trim() ? b.meta.name.trim().slice(0, 80) : 'Imported board';
      const valid = (Array.isArray(b?.strokes) ? b.strokes : []).map(deserialize).filter(Boolean);
      skipped += (Array.isArray(b?.strokes) ? b.strokes.length : 0) - valid.length;
      try {
        const meta = await createBoard(boards.some((x) => x.name === name) ? `${name} (imported)` : name, valid.map(serialize));
        meta.view = sanitizeView(b?.meta?.view);
        if (b?.meta?.paper) meta.paper = paperOf(b.meta); else delete meta.paper;
        await store.save({ ...meta }, null);
        added++;
      } catch (err) {
        setStatus(`Import stopped after ${added} board(s)${why(err)}.`);
        renderBoardList();
        return;
      }
    }
    renderBoardList();
    notify(`Imported ${added} board${added === 1 ? '' : 's'}${skipped ? `, skipping ${skipped} damaged stroke(s)` : ''}.`);
  });

  renderToolbar();
  updateCursor();
  resize();
  if (activeTool === MATHS && location.protocol !== 'file:') Maths.warm();

  (async () => {
    try {
      store = await BoardStore.open();
      navigator.storage?.persist?.().catch(() => {});
      if (store.kind !== 'indexeddb') {
        setStatus('This browser blocked its database, so boards are saved in small storage. Export backups regularly.');
      }
      boards = await store.list();
      const firstRun = !boards.length;
      if (firstRun) await createFirstBoard();
      const last = prefs.get('wb.lastBoard', null);
      await openBoard((boards.find((b) => b.id === last) || mostRecent()).id);
      if (firstRun && !strokes.length) showHint();
      offerReader();
    } catch (err) {
      setStatus(`Couldn't open your boards${why(err)}. Nothing was changed.`);
    }
  })();
})();
