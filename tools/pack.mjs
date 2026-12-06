#!/usr/bin/env node
// Indexes the creature pack into pack.json.
//   node tools/pack.mjs [pack folder]          (default: pack)
//   node tools/pack.mjs --names names.csv      rename creatures from your list (see below)
// - one entry per file in creatures/ (the file name becomes the creature's name);
// - links the shiny with the same file name in shiny/;
// - declares the icons in types/ and the orb in orb/;
// - keeps everything you already edited by hand; removes entries whose file is gone.
import { readdirSync, readFileSync, writeFileSync, existsSync, openSync, readSync, closeSync } from 'node:fs';
import { join, extname, basename } from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const args = process.argv.slice(2);
const ni = args.indexOf('--names');
let namesFile = ni >= 0 ? args.splice(ni, 2)[1] : null;
const dir = args[0] || fileURLToPath(new URL('../pack', import.meta.url));
// applied automatically when present in the pack: names.xlsx (spreadsheet) or names.csv
if (!namesFile) namesFile = ['names.xlsx', 'names.csv'].map((f) => join(dir, f)).find((f) => existsSync(f)) || null;
const pj = join(dir, 'pack.json');
const pack = existsSync(pj) ? JSON.parse(readFileSync(pj, 'utf8')) : { name: 'My pack', orb: null, types: {}, creatures: [] };
pack.creatures ||= [];
pack.types ||= {};

const IMG = /\.(gif|png|webp)$/i;
const list = sub => existsSync(join(dir, sub))
  ? readdirSync(join(dir, sub)).filter(n => IMG.test(n)).sort((a, b) => a.localeCompare(b, 'en', { numeric: true }))
  : [];
const nice = f => basename(f, extname(f)).replace(/[-_]+/g, ' ').replace(/\s+/g, ' ').trim().toUpperCase();

const files = list('creatures');
const shinies = new Set(list('shiny'));
const present = new Set(files.map(f => 'creatures/' + f));
const before = pack.creatures.length;
pack.creatures = pack.creatures.filter(c => present.has(c.file));
const removed = before - pack.creatures.length;
const known = new Map(pack.creatures.map(c => [c.file, c]));
let nextId = Math.max(0, ...pack.creatures.map(c => c.id || 0)) + 1;
let added = 0;
for (const f of files) {
  const key = 'creatures/' + f;
  let c = known.get(key);
  if (!c) {
    c = { id: nextId++, name: nice(f), file: key, types: ['normal'], rarity: 'common', activity: 'always' };
    pack.creatures.push(c);
    added++;
  }
  if (shinies.has(f)) c.shiny = 'shiny/' + f;
  else if (c.shiny && !existsSync(join(dir, c.shiny))) delete c.shiny;
}
pack.creatures.sort((a, b) => a.id - b.id);

for (const f of list('types')) {
  const k = basename(f, extname(f)).toLowerCase();
  pack.types[k] ||= {};
  pack.types[k].icon ||= 'types/' + f;
}

function pngSize(p) {
  const fd = openSync(p, 'r'); const b = Buffer.alloc(24); readSync(fd, b, 0, 24, 0); closeSync(fd);
  return b.toString('ascii', 12, 16) === 'IHDR' ? [b.readUInt32BE(16), b.readUInt32BE(20)] : null;
}
const orb = list('orb')[0];
if (pack.orb && !existsSync(join(dir, pack.orb.file || ''))) pack.orb = null;
if (orb && (!pack.orb || !existsSync(join(dir, pack.orb.file || '')))) {
  if (/\.png$/i.test(orb)) {
    const [w, h] = pngSize(join(dir, 'orb', orb)) || [32, 32];
    // by default: one row of square frames; fix by hand otherwise
    pack.orb = { file: 'orb/' + orb, width: h, height: h, frames: Math.max(1, Math.floor(w / h)) };
  } else pack.orb = { file: 'orb/' + orb };
}

// ---- names from a list: one line per creature, "file name; wanted name"
// (separator ; , or tab; a header line is ignored). The file name can be the base name
// ("bulu"): variants follow ("bulu-night" -> "<name> NIGHT").
let renamed = 0;
if (namesFile) {
  const key = (s) => s.toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/\.(gif|png|webp)$/, '').replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
  const map = new Map();
  const text = /\.xlsx$/i.test(namesFile)
    ? execFileSync('python3', [fileURLToPath(new URL('./names_xlsx.py', import.meta.url)), 'read', namesFile]).toString()
    : readFileSync(namesFile, 'utf8');
  for (const line of text.split(/\r?\n/)) {
    const cols = line.split(/[;\t,]/).map((x) => x.trim()).filter(Boolean);
    if (cols.length >= 2) map.set(key(cols[0]), cols[1]);
  }
  for (const c of pack.creatures) {
    const parts = key(basename(c.file)).split('-');
    for (let n = parts.length; n > 0; n--) {
      const hit = map.get(parts.slice(0, n).join('-'));
      if (hit) {
        const rest = parts.slice(n).join(' ').toUpperCase();
        c.name = (hit.toUpperCase() + (rest ? ' ' + rest : '')).trim();
        renamed++;
        break;
      }
    }
  }
}
writeFileSync(pj, JSON.stringify(pack, null, 2) + '\n');
const nShiny = pack.creatures.filter(c => c.shiny).length;
console.log(`${pack.creatures.length} creatures (${added} new, ${removed} removed) · ${nShiny} shiny · ${Object.keys(pack.types).length} types · orb: ${pack.orb ? pack.orb.file : 'drawn by code'}`);
if (namesFile) console.log(`${renamed} creatures renamed from ${namesFile}.`);
if (added) console.log('New creatures get type "normal" and rarity "common": adjust them in pack.json.');
