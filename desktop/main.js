const { app, BrowserWindow, Menu, dialog, net, protocol, session, shell } = require('electron');
const fs = require('node:fs');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const crypto = require('node:crypto');
const { Readable } = require('node:stream');
const { pipeline } = require('node:stream/promises');

const WEB_ROOT = app.isPackaged ? path.join(__dirname, 'web') : path.join(__dirname, '..');
const ORIGIN = 'app://mathboard';
const TYPES = {
  '.html': 'text/html', '.css': 'text/css', '.js': 'text/javascript', '.json': 'application/json',
  '.webmanifest': 'application/manifest+json', '.svg': 'image/svg+xml', '.png': 'image/png',
  '.ogg': 'audio/ogg', '.wasm': 'application/wasm',
};

protocol.registerSchemesAsPrivileged([{
  scheme: 'app',
  privileges: { standard: true, secure: true, supportFetchAPI: true, corsEnabled: true, stream: true, codeCache: true },
}]);

const primary = app.requestSingleInstanceLock();
if (!primary) app.quit();

let win = null;

async function serve(request) {
  const url = new URL(request.url);
  if (url.host !== 'mathboard') return new Response('Not found', { status: 404 });
  const rel = decodeURIComponent(url.pathname === '/' ? '/index.html' : url.pathname);
  const file = path.normalize(path.join(WEB_ROOT, rel));
  if (!file.startsWith(WEB_ROOT + path.sep)) return new Response('Not found', { status: 404 });
  if (!fs.existsSync(file) || !fs.statSync(file).isFile()) return new Response('Not found', { status: 404 });
  const response = await net.fetch(pathToFileURL(file).toString());
  const headers = new Headers(response.headers);
  headers.set('Content-Type', TYPES[path.extname(file)] || 'application/octet-stream');
  headers.set('Cross-Origin-Opener-Policy', 'same-origin');
  headers.set('Cross-Origin-Embedder-Policy', 'credentialless');
  headers.set('Cache-Control', 'no-cache');
  return new Response(response.body, { status: 200, headers });
}

const STORED_HOSTS = new Set(['cdn.jsdelivr.net', 'huggingface.co']);
const PREFETCH = require('./maths-files.json').files;
const bundledDir = app.isPackaged ? path.join(process.resourcesPath, 'maths-files') : path.join(__dirname, 'maths-files');
const libDir = () => path.join(app.getPath('userData'), 'libraries');
const libPath = (url) => path.join(libDir(), urlHash(url));
const downloading = new Map();

function libResponse(body, type, size) {
  const headers = { 'Content-Type': type, 'Access-Control-Allow-Origin': '*', 'Cross-Origin-Resource-Policy': 'cross-origin' };
  if (size) headers['Content-Length'] = String(size);
  return new Response(body, { status: 200, headers });
}

const urlHash = (url) => crypto.createHash('sha256').update(url).digest('hex');

const isStored = (url) => Promise.any([path.join(bundledDir, urlHash(url)), libPath(url)]
  .map((file) => fs.promises.access(`${file}.type`))).then(() => true, () => false);

async function storedFile(url) {
  for (const file of [path.join(bundledDir, urlHash(url)), libPath(url)]) {
    try {
      const type = await fs.promises.readFile(`${file}.type`, 'utf8');
      const { size } = await fs.promises.stat(file);
      return libResponse(Readable.toWeb(fs.createReadStream(file)), type, size);
    } catch {}
  }
  return null;
}

async function libraryFile(url) {
  const stored = await storedFile(url);
  if (stored) return stored;
  if (downloading.has(url)) {
    await downloading.get(url);
    return (await storedFile(url)) || net.fetch(url, { bypassCustomProtocolHandlers: true });
  }
  const response = await net.fetch(url, { bypassCustomProtocolHandlers: true });
  if (response.status !== 200 || !response.body) return response;
  const type = response.headers.get('content-type') || 'application/octet-stream';
  const [toPage, toDisk] = response.body.tee();
  const file = libPath(url);
  const done = (async () => {
    await fs.promises.mkdir(libDir(), { recursive: true });
    await pipeline(Readable.fromWeb(toDisk), fs.createWriteStream(`${file}.part`));
    await fs.promises.rename(`${file}.part`, file);
    await fs.promises.writeFile(`${file}.type`, type);
    await fs.promises.writeFile(`${file}.url`, url);
  })().catch(() => fs.promises.rm(`${file}.part`, { force: true }))
    .finally(() => downloading.delete(url));
  downloading.set(url, done);
  return libResponse(toPage, type, Number(response.headers.get('content-length')) || 0);
}

function handleHttps(request) {
  const url = new URL(request.url);
  if (STORED_HOSTS.has(url.hostname) && request.method === 'GET') return libraryFile(url.href);
  return net.fetch(request, { bypassCustomProtocolHandlers: true });
}

async function prefetch() {
  for (const url of PREFETCH) {
    if (await isStored(url)) continue;
    try {
      const response = await libraryFile(url);
      await response.body?.pipeTo(new WritableStream());
      await downloading.get(url);
    } catch {}
  }
}

const STATE_FILE = () => path.join(app.getPath('userData'), 'window.json');
function loadBounds() {
  try { return JSON.parse(fs.readFileSync(STATE_FILE(), 'utf8')); } catch { return {}; }
}
function saveBounds() {
  if (!win || win.isDestroyed()) return;
  try {
    fs.writeFileSync(STATE_FILE(), JSON.stringify({ ...win.getNormalBounds(), maximized: win.isMaximized() }));
  } catch {}
}

function createWindow() {
  const saved = loadBounds();
  win = new BrowserWindow({
    width: saved.width || 1280,
    height: saved.height || 820,
    x: saved.x, y: saved.y,
    minWidth: 480,
    minHeight: 360,
    title: 'Mathboard',
    icon: path.join(WEB_ROOT, 'icons', 'app-512.png'),
    backgroundColor: '#ffffff',
    show: false,
    webPreferences: { contextIsolation: true, nodeIntegration: false, sandbox: true },
  });
  if (saved.maximized) win.maximize();
  win.once('ready-to-show', () => win.show());
  win.on('close', saveBounds);

  win.webContents.setWindowOpenHandler(({ url }) => {
    if (/^https?:/.test(url)) shell.openExternal(url);
    return { action: 'deny' };
  });
  win.webContents.on('will-navigate', (event, url) => {
    if (!url.startsWith(ORIGIN)) { event.preventDefault(); if (/^https?:/.test(url)) shell.openExternal(url); }
  });

  win.webContents.on('will-prevent-unload', (event) => {
    const choice = dialog.showMessageBoxSync(win, {
      type: 'warning',
      buttons: ['Close anyway', 'Stay'],
      defaultId: 1,
      cancelId: 1,
      message: "Your latest changes couldn't be saved.",
      detail: 'Stay and export a backup from the boards panel to keep them.',
    });
    if (choice === 0) event.preventDefault();
  });

  win.loadURL(`${ORIGIN}/`);
}

function setMenu() {
  if (process.platform !== 'darwin') { Menu.setApplicationMenu(null); return; }
  Menu.setApplicationMenu(Menu.buildFromTemplate([
    { role: 'appMenu' },
    { role: 'editMenu' },
    { role: 'windowMenu' },
  ]));
}

app.on('second-instance', () => {
  if (!win) return;
  if (win.isMinimized()) win.restore();
  win.focus();
});

function addToAppsMenu() {
  const image = process.env.APPIMAGE;
  if (process.platform !== 'linux' || !image) return;
  try {
    const data = process.env.XDG_DATA_HOME || path.join(app.getPath('home'), '.local', 'share');
    const iconDir = path.join(data, 'icons', 'hicolor', '512x512', 'apps');
    const entryDir = path.join(data, 'applications');
    fs.mkdirSync(iconDir, { recursive: true });
    fs.mkdirSync(entryDir, { recursive: true });
    const icon = path.join(iconDir, 'mathboard.png');
    if (!fs.existsSync(icon)) fs.writeFileSync(icon, fs.readFileSync(path.join(WEB_ROOT, 'icons', 'app-512.png')));
    const entry = [
      '[Desktop Entry]', 'Type=Application', 'Name=Mathboard',
      'Comment=An infinite whiteboard for smooth mouse drawing and handwritten maths',
      `Exec="${image.replace(/(["`$\\])/g, '\\\\$1')}" --no-sandbox %U`, `Icon=${icon}`, 'StartupWMClass=mathboard',
      'Categories=Education;Math;', 'Terminal=false', '',
    ].join('\n');
    const file = path.join(entryDir, 'mathboard.desktop');
    if (!fs.existsSync(file) || fs.readFileSync(file, 'utf8') !== entry) fs.writeFileSync(file, entry);
  } catch {}
}

if (primary) app.whenReady().then(() => {
  addToAppsMenu();
  protocol.handle('app', serve);
  protocol.handle('https', handleHttps);
  session.defaultSession.setPermissionRequestHandler((_wc, permission, callback) => {
    callback(permission === 'clipboard-sanitized-write');
  });
  setMenu();
  createWindow();
  prefetch();
  app.on('activate', () => { if (BrowserWindow.getAllWindows().length === 0) createWindow(); });
});

app.on('window-all-closed', () => { if (process.platform !== 'darwin') app.quit(); });
