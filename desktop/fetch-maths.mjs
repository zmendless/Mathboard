import { createHash } from 'node:crypto';
import { createWriteStream } from 'node:fs';
import { mkdir, readFile, rename, stat, writeFile } from 'node:fs/promises';
import { Readable } from 'node:stream';
import { pipeline } from 'node:stream/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { files, licences } = JSON.parse(await readFile(path.join(here, 'maths-files.json'), 'utf8'));
const out = path.join(here, 'maths-files');
await mkdir(path.join(out, 'licences'), { recursive: true });

async function download(url, file) {
  const res = await fetch(url);
  if (!res.ok) throw new Error(`${url}: HTTP ${res.status}`);
  await pipeline(Readable.fromWeb(res.body), createWriteStream(`${file}.part`));
  await rename(`${file}.part`, file);
  return res.headers.get('content-type') || 'application/octet-stream';
}

let total = 0;
for (const url of files) {
  const file = path.join(out, createHash('sha256').update(url).digest('hex'));
  try { await stat(`${file}.type`); } catch {
    process.stdout.write(`downloading ${url}\n`);
    const type = await download(url, file);
    await writeFile(`${file}.type`, type);
    await writeFile(`${file}.url`, url);
  }
  total += (await stat(file)).size;
}
for (const [name, url] of Object.entries(licences)) {
  const file = path.join(out, 'licences', name);
  try { await stat(file); } catch { await download(url, file); }
}
console.log(`maths files ready: ${files.length} files, ${(total / 1e6).toFixed(0)} MB`);
