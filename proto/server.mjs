#!/usr/bin/env node
// Small local server for the Creature Hunt prototype (127.0.0.1 only, no outside network access).
//   node proto/server.mjs
// - serves the prototype and the pack (proto/ and pack/ folders);
// - GET/POST /api/state?pack=…  : the save (dex + current encounter + time since the last encounter)
//                                → proto/saves/state-<pack>.json (the previous version is kept as a copy);
// - POST /api/capture           : one file per caught creature → proto/saves/captures/.
import http from 'node:http';
import { readFile, writeFile, mkdir, rename, copyFile } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { join, extname, normalize, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const SAVE = join(ROOT, 'proto', 'saves');
const CAPS = join(SAVE, 'captures');
const PORT = Number(process.env.PORT) || 8765;
const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json; charset=utf-8',
  '.png': 'image/png', '.gif': 'image/gif', '.webp': 'image/webp', '.jpg': 'image/jpeg', '.md': 'text/plain; charset=utf-8', '.css': 'text/css' };

const slug = s => String(s || 'pack').normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/[^a-zA-Z0-9]+/g, '-').replace(/^-|-$/g, '').slice(0, 60) || 'pack';
const send = (res, code, body, type = 'application/json; charset=utf-8') => { res.writeHead(code, { 'content-type': type, 'cache-control': 'no-store' }); res.end(body); };
function readBody(req, max = 4 << 20) {
  return new Promise((ok, ko) => {
    let n = 0; const parts = [];
    req.on('data', c => { n += c.length; if (n > max) { ko(new Error('too large')); req.destroy(); } else parts.push(c); });
    req.on('end', () => ok(Buffer.concat(parts).toString('utf8')));
    req.on('error', ko);
  });
}
async function writeAtomic(file, text) {
  const tmp = file + '.tmp';
  await writeFile(tmp, text);
  if (existsSync(file)) await copyFile(file, file.replace(/\.json$/, '.previous.json'));
  await rename(tmp, file);
}

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://127.0.0.1');
    if (url.pathname === '/api/state') {
      const file = join(SAVE, `state-${slug(url.searchParams.get('pack'))}.json`);
      if (req.method === 'GET') return send(res, 200, existsSync(file) ? await readFile(file, 'utf8') : '{}');
      if (req.method === 'POST') {
        const data = JSON.parse(await readBody(req));
        data.savedAt = new Date().toISOString();
        await mkdir(SAVE, { recursive: true });
        await writeAtomic(file, JSON.stringify(data, null, 1));
        return send(res, 200, '{"ok":true}');
      }
    }
    if (url.pathname === '/api/capture' && req.method === 'POST') {
      const c = JSON.parse(await readBody(req, 64 << 10));
      await mkdir(CAPS, { recursive: true });
      const stamp = new Date().toISOString().replace(/[:.]/g, '-');
      await writeFile(join(CAPS, `${stamp}_${String(c.id).padStart(4, '0')}_${slug(c.name)}${c.shiny ? '_shiny' : ''}.json`), JSON.stringify(c, null, 1));
      return send(res, 200, '{"ok":true}');
    }
    if (url.pathname.startsWith('/api/')) return send(res, 404, '{"error":"unknown"}');
    // static files
    let p = decodeURIComponent(url.pathname);
    if (p === '/') p = '/proto/creature-hunt.html';
    if (!/^\/(proto|pack)\//.test(p)) return send(res, 403, 'forbidden', 'text/plain');
    const file = normalize(join(ROOT, p));
    if (!file.startsWith(ROOT.endsWith(sep) ? ROOT : ROOT + sep) || file.startsWith(SAVE)) return send(res, 403, 'forbidden', 'text/plain');
    if (!existsSync(file)) return send(res, 404, 'not found', 'text/plain');
    send(res, 200, await readFile(file), MIME[extname(file).toLowerCase()] || 'application/octet-stream');
  } catch (e) {
    send(res, 500, JSON.stringify({ error: String(e.message || e) }));
  }
});
server.listen(PORT, '127.0.0.1', () => {
  console.log(`Prototype: http://127.0.0.1:${PORT}/proto/creature-hunt.html`);
  console.log(`Saves: ${SAVE}`);
});
