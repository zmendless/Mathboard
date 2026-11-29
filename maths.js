const Maths = (() => {
  const SIZE = 448, MEAN = 0.9545467, STD = 0.15394445;
  const WORK_PX = 1024;
  const INK = 200;
  const MATHJAX_URL = 'https://cdn.jsdelivr.net/npm/mathjax@3.2.2/es5/tex-svg.js';
  const EM_PX = 40;

  function pixels(bounds, draw) {
    const bw = bounds.maxX - bounds.minX, bh = bounds.maxY - bounds.minY;
    const ws = WORK_PX / Math.max(bw, bh, 1);
    const work = new OffscreenCanvas(Math.ceil(bw * ws) + 2, Math.ceil(bh * ws) + 2);
    const wctx = work.getContext('2d', { willReadFrequently: true });
    wctx.fillStyle = '#fff';
    wctx.fillRect(0, 0, work.width, work.height);
    wctx.setTransform(ws, 0, 0, ws, 1 - bounds.minX * ws, 1 - bounds.minY * ws);
    draw(wctx);

    const px = wctx.getImageData(0, 0, work.width, work.height).data;
    let x0 = work.width, y0 = work.height, x1 = -1, y1 = -1;
    for (let y = 0; y < work.height; y++) {
      for (let x = 0; x < work.width; x++) {
        if (px[(y * work.width + x) * 4] < INK) { x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
      }
    }
    const out = new Float32Array(SIZE * SIZE);
    if (x1 < 0) return out;
    const cw = x1 - x0 + 1, ch = y1 - y0 + 1;
    const s = Math.min((SIZE - 1) / Math.min(cw, ch), SIZE / Math.max(cw, ch));
    const nw = Math.max(1, Math.round(cw * s)), nh = Math.max(1, Math.round(ch * s));
    const small = new OffscreenCanvas(nw, nh);
    const sctx = small.getContext('2d', { willReadFrequently: true });
    sctx.imageSmoothingQuality = 'high';
    sctx.drawImage(work, x0, y0, cw, ch, 0, 0, nw, nh);
    const grey = sctx.getImageData(0, 0, nw, nh).data;
    for (let y = 0; y < nh; y++) for (let x = 0; x < nw; x++) out[y * SIZE + x] = (grey[(y * nw + x) * 4] / 255 - MEAN) / STD;
    return out;
  }

  function tidy(tex) {
    let t = tex.trim().replace(/^\\\[/, '').replace(/\\\]$/, '').replace(/^\$+|\$+$/g, '').trim();
    const bold = t.match(/^\\boldsymbol\{([\s\S]*)\}$/);
    if (bold && balanced(bold[1])) t = bold[1].trim();
    t = t.replace(/(?<!\\)[.,;]\s*$/, '').trim();
    return t;
  }
  function balanced(t) {
    let depth = 0;
    for (let i = 0; i < t.length; i++) {
      if (t[i] === '\\') i++;
      else if (t[i] === '{') depth++;
      else if (t[i] === '}' && --depth < 0) return false;
    }
    return depth === 0;
  }

  let worker = null, nextId = 0, progressListener = null;
  const waiting = new Map();

  function startWorker() {
    worker = new Worker('maths-worker.js', { type: 'module' });
    worker.onmessage = ({ data }) => {
      if (data.progress !== undefined) { progressListener?.(data.progress, data.total); return; }
      if (data.warmed !== undefined) { warmDone?.(data.warmed ? null : new Error(data.error)); return; }
      const job = waiting.get(data.id);
      if (!job) return;
      waiting.delete(data.id);
      if (data.error) job.reject(new Error(data.error));
      else job.resolve(tidy(data.tex || ''));
    };
    worker.onerror = (e) => {
      e.preventDefault?.();
      for (const job of waiting.values()) job.reject(new Error(e.message || 'The maths reader stopped.'));
      waiting.clear();
      worker = null;
    };
  }

  let warming = null, warmDone = null;
  function warm(onProgress) {
    if (onProgress) progressListener = onProgress;
    if (!warming) {
      warming = new Promise((resolve, reject) => { warmDone = (err) => (err ? reject(err) : resolve()); });
      warming.catch(() => { warming = null; });
      if (!worker) startWorker();
      worker.postMessage({ warm: true });
    }
    return warming;
  }

  async function saved() {
    try {
      if (!(await caches.has('transformers-cache'))) return false;
      return (await (await caches.open('transformers-cache')).keys()).some((r) => r.url.endsWith('.onnx'));
    } catch {
      return false;
    }
  }

  function read(bounds, draw, onProgress) {
    if (!worker) startWorker();
    progressListener = onProgress;
    const data = pixels(bounds, draw), id = ++nextId;
    return new Promise((resolve, reject) => {
      waiting.set(id, { resolve, reject });
      worker.postMessage({ id, pixels: data }, [data.buffer]);
    });
  }

  let mathjax = null;
  function loadMathJax() {
    if (!mathjax) {
      mathjax = new Promise((resolve, reject) => {
        window.MathJax = { startup: { typeset: false }, svg: { fontCache: 'none' } };
        const script = document.createElement('script');
        script.src = MATHJAX_URL;
        script.async = true;
        script.onload = () => window.MathJax.startup.promise.then(resolve, reject);
        script.onerror = () => { mathjax = null; script.remove(); reject(new Error("The maths typesetter couldn't be loaded.")); };
        document.head.append(script);
      });
    }
    return mathjax;
  }

  const STORE_DB = 'mathboard-typeset', STORE_MAX = 3000;
  let storeDb = null;
  function openStore() {
    if (!storeDb) {
      storeDb = new Promise((resolve) => {
        try {
          const r = indexedDB.open(STORE_DB, 1);
          r.onupgradeneeded = () => r.result.createObjectStore('svg');
          r.onsuccess = () => resolve(r.result);
          r.onerror = () => resolve(null);
        } catch { resolve(null); }
      });
    }
    return storeDb;
  }
  const storeKey = (tex) => `${MATHJAX_URL}\n${tex}`;
  async function stored(tex) {
    const db = await openStore();
    if (!db) return null;
    return new Promise((resolve) => {
      try {
        const r = db.transaction('svg').objectStore('svg').get(storeKey(tex));
        r.onsuccess = () => resolve(r.result?.markup ? r.result : null);
        r.onerror = () => resolve(null);
      } catch { resolve(null); }
    });
  }
  async function keep(tex, result) {
    const db = await openStore();
    if (!db) return;
    try {
      const os = db.transaction('svg', 'readwrite').objectStore('svg');
      os.put({ ...result, at: Date.now() }, storeKey(tex));
      if (Math.random() < 0.02) {
        const count = os.count();
        count.onsuccess = () => {
          if (count.result <= STORE_MAX) return;
          const all = os.getAll();
          all.onsuccess = () => {
            const keys = os.getAllKeys();
            keys.onsuccess = () => {
              const order = all.result.map((v, i) => [v.at || 0, keys.result[i]]).sort((a, b) => a[0] - b[0]);
              for (const [, key] of order.slice(0, count.result - STORE_MAX)) os.delete(key);
            };
          };
        };
      }
    } catch {}
  }

  const typesetCache = new Map();
  function typeset(tex) {
    if (!typesetCache.has(tex)) {
      const job = stored(tex).then((kept) => kept ? { markup: kept.markup, w: kept.w, h: kept.h } : loadMathJax().then(async () => {
        const node = await window.MathJax.tex2svgPromise(tex, { display: true });
        const svg = node.querySelector('svg');
        if (!svg || svg.querySelector('[data-mml-node="merror"]')) throw new Error('Not valid LaTeX.');
        const [, , vw, vh] = svg.getAttribute('viewBox').split(/[\s,]+/).map(Number);
        const w = (vw / 1000) * EM_PX, h = (vh / 1000) * EM_PX;
        svg.setAttribute('width', w);
        svg.setAttribute('height', h);
        svg.removeAttribute('style');
        const result = { markup: new XMLSerializer().serializeToString(svg), w, h };
        keep(tex, result);
        return result;
      }));
      job.catch(() => typesetCache.delete(tex));
      if (typesetCache.size > 500) typesetCache.delete(typesetCache.keys().next().value);
      typesetCache.set(tex, job);
    }
    return typesetCache.get(tex);
  }

  return { read, warm, saved, typeset, EM_PX };
})();
