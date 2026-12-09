#!/usr/bin/env node
// Mac relay for DeskDex (USB cable only, no network).
//   node relay/relay.mjs                  run the relay (or start it with the Mac: sh relay/install.sh)
//   node relay/relay.mjs force            trigger an encounter now (test)
//   node relay/relay.mjs weather rain     force the weather (sun clouds rain storm snow fog); "auto" = normal weather
//   node relay/relay.mjs status           show dex progress
//   node relay/relay.mjs throw | restart  tests (tap the screen / unplug-replug)
// Dex: http://127.0.0.1:8766/   ·   Saves: relay/saves/ (state.json + catches/)
//
// The relay picks the encounters (10 to 30 min apart by default, adjustable), renders the landscape
// (prototype code), prepares the pack images (sprite.py) and stores a record of every catch.
import { execFile, execFileSync } from 'node:child_process';
import { existsSync, readFileSync, writeFileSync, renameSync, copyFileSync, mkdirSync, readdirSync, openSync, closeSync, writeSync, constants as FS } from 'node:fs';
import { createServer } from 'node:http';
import { join, dirname, extname, normalize, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import tty from 'node:tty';
import * as M from './world.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const PACK = process.env.HUNT_PACK || join(HERE, '..', 'pack');
const SAVE = join(HERE, 'saves');
const CATCHES = join(SAVE, 'catches');
const STATE = join(SAVE, 'state.json');
const HTTP_PORT = 8766;
// delay between two encounters: random between min and max (minutes), counted from the end of
// the previous one. 10–30 min by default, adjustable from the Dex app (kept in state.delay).
const DEFAULT_DELAY = { min: 10, max: 30 };
const log = (...a) => console.log(new Date().toTimeString().slice(0, 8), ...a);

// ---------------------------------------------------------------- command line client
const cmd = process.argv[2];
if (cmd) {
  const api = (p, method = 'GET') => fetch(`http://127.0.0.1:${HTTP_PORT}${p}`, { method }).then((r) => r.json());
  try {
    if (cmd === 'force') console.log((await api('/api/force', 'POST')).message);
    else if (cmd === 'weather') console.log((await api('/api/weather?w=' + encodeURIComponent(process.argv[3] || 'auto'), 'POST')).message);
    else if (cmd === 'sleep' || cmd === 'wake') console.log((await api('/api/sleep?on=' + (cmd === 'sleep' ? 1 : 0), 'POST')).message);
    else if (cmd === 'throw' || cmd === 'restart') console.log((await api('/api/test?x=' + cmd, 'POST')).message);
    else if (cmd === 'status') { const e = await api('/api/status'); console.log(`Dex: ${e.caught} caught / ${e.total} · ${e.missed} missed · board ${e.board ? 'connected' : 'not connected'} · weather ${e.weather} · next encounter ${e.next}`); }
    else console.log('usage: node relay/relay.mjs [force | weather <sun|clouds|rain|storm|snow|fog|auto> | status | sleep | wake | throw | restart]');
  } catch { console.log('The DeskDex relay is not running. Start it with: node relay/relay.mjs'); }
  process.exit(0);
}

// ---------------------------------------------------------------- pack
const pack = JSON.parse(readFileSync(join(PACK, 'pack.json'), 'utf8'));
const SPECIES = pack.creatures.map((c, i) => ({
  id: c.id ?? i + 1,
  name: String(c.name || c.file.split('/').pop().replace(/\.\w+$/, '')).toUpperCase(),
  rar: Math.max(0, M.RKEYS.indexOf(c.rarity)),
  act: M.ACT[c.activity] ? c.activity : 'always',
  cond: c.legend ? { p: c.legend.period, w: c.legend.weather } : null,
  biome: M.BIOMES.includes(c.biome) ? c.biome : null,
  src: c.file, shinySrc: c.shiny || null,
}));
const BY_ID = new Map(SPECIES.map((s) => [s.id, s]));
log(`Pack "${pack.name}": ${SPECIES.length} creatures`);

// ---------------------------------------------------------------- saves
mkdirSync(CATCHES, { recursive: true });
let state = { dex: {}, lastEncounter: 0, seen: [] };
try { state = { ...state, ...JSON.parse(readFileSync(STATE, 'utf8')) }; } catch { /* first run */ }
// which side of the animation screen the board sits on (set from the Dex app, kept in state.json)
const boardSide = () => state.boardSide || (process.env.HUNT_MAC_SIDE === 'left' ? 'right' : 'left');
const delay = () => state.delay || DEFAULT_DELAY;
function planNext(from = Date.now()) {
  const { min, max } = delay();
  state.nextAt = from + (min + Math.random() * Math.max(0, max - min)) * 60000;
}
function save() {
  state.pack = pack.name;
  state.savedAt = new Date().toISOString();
  const tmp = STATE + '.tmp';
  writeFileSync(tmp, JSON.stringify(state, null, 1));
  if (existsSync(STATE)) copyFileSync(STATE, STATE.replace(/\.json$/, '.previous.json'));
  renameSync(tmp, STATE);
}
const entry = (id) => state.dex[id] || (state.dex[id] = { s: 0, c: 0, sh: 0 });
const caughtCount = () => Object.values(state.dex).filter((d) => d.c).length;
const slug = (s) => String(s).normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/[^a-zA-Z0-9]+/g, '-').replace(/^-|-$/g, '');

// ---------------------------------------------------------------- weather
// By default: simulated weather, NO network access.
// Real weather (optional): HUNT_LAT=48.85 HUNT_LON=2.35 node relay/relay.mjs
// → the Mac asks Open-Meteo every 20 min (free, no account). The board itself always stays
// offline. With no answer for 2 h, it falls back to simulated weather.
const LAT = process.env.HUNT_LAT ? +process.env.HUNT_LAT : null, LON = process.env.HUNT_LON ? +process.env.HUNT_LON : null;
let forcedWeather = null, realWeather = null;  // { k, code, at }
function wmo(c) {
  if (c <= 1) return 'sun';
  if (c <= 3) return 'clouds';
  if (c === 45 || c === 48) return 'fog';
  if ((c >= 71 && c <= 77) || c === 85 || c === 86) return 'snow';
  if (c >= 95) return 'storm';
  return 'rain';  // drizzle, rain, showers (51-67, 80-82)
}
async function updateWeather() {
  try {
    const r = await fetch(`https://api.open-meteo.com/v1/forecast?latitude=${LAT}&longitude=${LON}&current=weather_code`, { signal: AbortSignal.timeout(10000) });
    const j = await r.json();
    const code = j?.current?.weather_code;
    if (typeof code !== 'number') throw new Error('unexpected response');
    const k = wmo(code);
    if (!realWeather || realWeather.k !== k) log(`[weather] ${k} (code ${code})`);
    realWeather = { k, code, at: Date.now() };
  } catch (e) { log('[weather] unavailable:', e.message); }
}
if (LAT !== null && LON !== null) { updateWeather(); setInterval(updateWeather, 20 * 60000); }
else log('[weather] simulated (set HUNT_LAT / HUNT_LON for real weather)');
function simulatedWeather() {
  const d = new Date(), slot = Math.floor(d.getHours() / 3), m = d.getMonth();
  const r = M.rng(d.getFullYear() * 10000 + (m + 1) * 100 + d.getDate() * 8 + slot)();
  const winter = m === 11 || m <= 1;
  const table = [['sun', .34], ['clouds', .26], ['rain', .16], ['storm', .05], ['snow', winter ? .1 : 0], ['fog', .09]];
  const sum = table.reduce((s, [, w]) => s + w, 0);
  let x = r * sum;
  for (const [k, w] of table) { x -= w; if (x <= 0) return k; }
  return 'sun';
}
function weather() {
  if (forcedWeather) return forcedWeather;
  if (realWeather && Date.now() - realWeather.at < 2 * 3600e3) return realWeather.k;
  return simulatedWeather();
}
const weatherSource = () => forcedWeather ? 'forced' : realWeather && Date.now() - realWeather.at < 2 * 3600e3 ? 'real' : 'simulated';
const periodNow = () => { const d = new Date(); return M.period(d.getHours() + d.getMinutes() / 60); };
const hourNow = () => { const d = new Date(); return d.getHours() + d.getMinutes() / 60; };
const tint = (biome) => biome === 'cave' ? [172, 166, 206] : M.mul(M.PTINT[periodNow()], M.WTINT[weather()]);
const WIDX = ['sun', 'clouds', 'rain', 'storm', 'snow', 'fog'];

// Rule: never a creature you already caught (missed ones can come back).
// Once the dex is complete, everyone can come back.
function pickSpecies(P, w) {
  const left = SPECIES.some((s) => !state.dex[s.id]?.c);
  let sum = 0;
  const ws = SPECIES.map((s) => { const v = left && state.dex[s.id]?.c ? 0 : M.weightOf(s, P, w); sum += v; return v; });
  if (!sum) return SPECIES.find((s) => !state.dex[s.id]?.c) || SPECIES[0];  // none fits the current time or weather
  let x = Math.random() * sum;
  for (let i = 0; i < SPECIES.length; i++) { x -= ws[i]; if (x <= 0) return SPECIES[i]; }
  return SPECIES[0];
}
// landscape "of the moment" when there is no encounter: same draw as the prototype, fixed for the hour
function idleBiome() {
  const d = new Date(), r = M.rng(d.getFullYear() * 1000 + d.getMonth() * 50 + d.getDate() * 24 + d.getHours());
  const P = periodNow(), w = weather();
  let sum = 0;
  const ws = M.BIOMES.map((b) => { const v = M.biomeWeight(b, P, w); sum += v; return v; });
  let x = r() * sum;
  for (let i = 0; i < M.BIOMES.length; i++) { x -= ws[i]; if (x <= 0) return M.BIOMES[i]; }
  return 'meadow';
}

// ---------------------------------------------------------------- USB link
let link = null, ok = false, board = { enc: 0, asleep: false }, waitK = null, busy = false;
const rgb565 = (r, g, b) => ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);
const h4 = (v) => v.toString(16).padStart(4, '0');

function closeLink(why) {
  if (!link) return;
  try { link.rs.destroy(); } catch {}
  try { closeSync(link.fd); } catch {}
  link = null;
  if (ok) log('[board] disconnected', why || '');
  ok = false;
}
function writeAll(s) {
  const buf = Buffer.from(s);
  let off = 0, tries = 0;
  while (off < buf.length) {
    try { off += writeSync(link.fd, buf, off, buf.length - off); tries = 0; }
    catch (e) {
      if (e.code !== 'EAGAIN' || ++tries > 400) throw e;
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 5);
    }
  }
}
function send(line) {
  if (!link) return false;
  try { writeAll(line + '\n'); return true; } catch (e) { closeLink(e.code || e.message); return false; }
}
// sends many lines in ~6 KB chunks, waiting for the board to keep up ("Z" -> "k")
async function sendMany(lines) {
  let chunk = '';
  for (const l of lines) {
    chunk += l + '\n';
    if (chunk.length > 6000) { if (!(await flushChunk(chunk))) return false; chunk = ''; }
  }
  return chunk ? flushChunk(chunk) : true;
}
function flushChunk(chunk) {
  return new Promise((res) => {
    if (!link) return res(false);
    try { writeAll(chunk + 'Z\n'); } catch (e) { closeLink(e.code); return res(false); }
    const t = setTimeout(() => { waitK = null; res(false); }, 4000);
    waitK = () => { clearTimeout(t); waitK = null; res(true); };
  });
}

function bgLines(biome) {
  const d = M.buildBg(biome, weather(), hourNow());
  const G0 = M.GROUND[biome] || M.GROUND.meadow, T = tint(biome);
  const base = M.mul(M.mix(G0, biome === 'snow' ? [150, 170, 190] : [20, 60, 25], .38), T);
  const tip = M.mul(weather() === 'snow' ? [240, 245, 250] : M.mix(G0, [255, 255, 255], .25), T);
  const out = [`B ${M.BIOMES.indexOf(biome)} ${h4(rgb565(...base))} ${h4(rgb565(...tip))}`];
  for (let y = 0; y < 86; y++) {
    let row = '';
    for (let x = 0; x < 160; x++) { const i = (y * 160 + x) * 4; row += h4(rgb565(d[i], d[i + 1], d[i + 2])); }
    out.push(`b ${y} ${row}`);
  }
  return out;
}
function spriteLines(slot, id, img) {
  const out = [`S ${slot} ${id} ${img.frames.length} ${img.w} ${img.h} ${img.durs.join(',')}`];
  out.push(`L ${slot} ${img.pal.map((c) => h4(rgb565(...c))).join('')}`);
  img.frames.forEach((hex, f) => { for (let y = 0; y < img.h; y++) out.push(`p ${slot} ${f} ${y} ${hex.slice(y * img.w * 2, (y + 1) * img.w * 2)}`); });
  return out;
}
// the Python that has the imaging library (Pillow): python.org's first
const PY = [process.env.HUNT_PYTHON, '/Library/Frameworks/Python.framework/Versions/Current/bin/python3', '/opt/homebrew/bin/python3', '/usr/bin/python3']
  .filter(Boolean).find((p) => { try { execFileSync(p, ['-c', 'import PIL'], { stdio: 'ignore' }); return true; } catch { return false; } }) || 'python3';
function prepare(args) {
  return JSON.parse(execFileSync(PY, [join(HERE, 'sprite.py'), ...args], { maxBuffer: 64 << 20 }).toString());
}
function creatureImg(sp, shiny, biome) {
  const file = shiny && sp.shinySrc ? sp.shinySrc : sp.src;
  return prepare(['creature', join(PACK, file), tint(biome).join(','), shiny && !sp.shinySrc ? '150' : '0']);
}

let lastIdleKey = '';
async function sendIdle(force) {
  const biome = idleBiome(), key = `${biome}|${weather()}|${new Date().getHours()}`;
  if (!force && key === lastIdleKey) return;
  lastIdleKey = key;
  busy = true;
  await sendMany(bgLines(biome));
  busy = false;
}
async function sendWorld() {
  send('T ' + Math.floor(Date.now() / 1000));
  send('W ' + WIDX.indexOf(weather()));
  send(`I ${caughtCount()} ${SPECIES.length}`);
  send('O ' + (boardSide() === 'right' ? 'L' : 'R'));  // the orb leaves the board toward the screen
}
async function sendOrb() {
  if (!pack.orb?.file || !/\.png$/i.test(pack.orb.file)) return;
  try {
    const o = pack.orb;
    const img = prepare(['sheet', join(PACK, o.file), String(o.width || 32), String(o.height || 32), '1']);  // the sheet holds 3 states (normal, dark, gold): only the first goes to the board, it spins in flight
    await sendMany(spriteLines(1, 0, img));
  } catch (e) { log('[orb]', e.message); }
}
async function resumeEncounter(id, shiny, biomeIdx) {
  const sp = BY_ID.get(id);
  if (!sp) return;
  const biome = M.BIOMES[biomeIdx] || 'meadow';
  busy = true;
  await sendMany(bgLines(biome));
  try { await sendMany(spriteLines(0, id, creatureImg(sp, shiny, biome))); } catch (e) { log('[image]', sp.name, e.message); }
  busy = false;
}

async function encounter(why) {
  if (board.asleep) return 'The board is asleep (night mode): tap it to wake it up.';
  if (!ok || busy || board.enc) return 'The board is busy or not connected.';
  const P = periodNow(), w = weather();
  const sp = pickSpecies(P, w);
  const shiny = Math.random() < M.SHINY_RATE;
  const biome = sp.biome || M.pickBiome(P, w);
  busy = true;
  board.enc = sp.id;
  state.lastEncounter = Date.now();
  state.nextAt = 0;  // rescheduled when the encounter ends
  save();
  log(`[encounter] ${sp.name}${shiny ? ' ✦' : ''} · ${M.RAR[sp.rar].n} · ${M.BIOME_N[biome]} (${why})`);
  await sendMany(bgLines(biome));
  try { if (!(await sendMany(spriteLines(0, sp.id, creatureImg(sp, shiny, biome))))) log('[image]', sp.name, ': the board did not receive all of it'); } catch (e) { log('[image]', sp.name, e.message); }
  send(`E ${sp.id} ${sp.rar} ${shiny ? 1 : 0} ${M.BIOMES.indexOf(biome)} ${boardName(sp.name)}`);
  busy = false;
  return `Encounter: ${sp.name}${shiny ? ' (shiny)' : ''}.`;
}

// the board font is ASCII only: strip accents (É -> E), ♀/♂ -> F/M
function boardName(n) {
  return n.replace(/♀/g, 'F').replace(/♂/g, 'M').normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^\x20-\x7e]/g, '').slice(0, 22);
}

function notify(title, text) {
  if (process.env.HUNT_NOTIFY !== '1') return;  // the Dex app's menu bar popup replaces the notification
  const esc = (s) => String(s).replace(/["\\]/g, '');
  execFile('osascript', ['-e', `display notification "${esc(text)}" with title "${esc(title)}"`], () => {});
}

function onEvent(kind, seq, id, shiny, extra) {
  send('a ' + seq);
  if (state.seen.includes(seq + ':' + kind + ':' + id)) return;  // already counted (resent after a disconnect)
  state.seen.push(seq + ':' + kind + ':' + id);
  if (state.seen.length > 80) state.seen = state.seen.slice(-80);
  const sp = BY_ID.get(id), e = entry(id), name = sp ? sp.name : '#' + id;
  if (kind === 'V') { e.s++; if (shiny) e.ss = 1; e.last = Date.now(); }
  if (kind === 'C') {
    const isNew = !e.c;
    e.c++; if (shiny) e.sh = 1;
    send('Y ' + (isNew ? 1 : 0));
    send(`I ${caughtCount()} ${SPECIES.length}`);
    const stamp = new Date().toISOString().replace(/[:.]/g, '-');
    writeFileSync(join(CATCHES, `${stamp}_${String(id).padStart(4, '0')}_${slug(name)}${shiny ? '_shiny' : ''}.json`),
      JSON.stringify({ id, name, file: sp?.src || null, shiny: !!shiny, rarity: sp ? M.RKEYS[sp.rar] : null, throw: extra, weather: weather(), period: periodNow(), date: new Date().toISOString(), pack: pack.name }, null, 1));
    state.last = { id, name, shiny: !!shiny, isNew, rarity: sp ? M.RAR[sp.rar].n : '', at: Date.now(), image: sp ? '/pack/' + (shiny && sp.shinySrc ? sp.shinySrc : sp.src) : null };
    log(`[catch] ${name}${shiny ? ' ✦' : ''} on throw ${extra}${isNew ? ' — new!' : ''}`);
    setTimeout(() => notify('DeskDex', `${name}${shiny ? ' ✦ shiny' : ''} caught${isNew ? ' — new in the dex' : ''} (${caughtCount()} / ${SPECIES.length})`), 2000);
  }
  if (kind === 'C' || kind === 'M') planNext();
  if (kind === 'M') { e.miss = (e.miss || 0) + 1; log(`[missed] ${name}${extra ? ' (5 min without interaction)' : ''}`); }
  save();
}

function onLine(line) {
  if (line === 'k') { if (waitK) waitK(); return; }
  if (line.startsWith('H hunt')) {
    if (!ok) log('[board] connected on', link.port);
    ok = true;
    sendWorld();
    return;
  }
  if (line.startsWith('H ')) { closeLink('the board is running another program'); return; }
  let m = line.match(/^N (\d+) (\d+) (\d+)$/);
  if (m && ok) {
    const id = +m[1];
    board.enc = id;
    if (id) resumeEncounter(id, +m[2] === 1, +m[3]);
    else (async () => { if (!board.orbSent) { board.orbSent = true; await sendOrb(); } sendIdle(true); })();
    return;
  }
  m = line.match(/^D ([01])$/);
  if (m && ok) {  // night mode: no encounters while the board sleeps
    const asleep = m[1] === '1';
    if (asleep !== board.asleep) {
      board.asleep = asleep;
      log(asleep ? '[night] board asleep, no encounters' : '[night] board awake');
      if (!asleep) { if (!board.enc) { planNext(); lastIdleKey = ''; sendIdle(true); } save(); }
    }
    return;
  }
  m = line.match(/^([VCM]) (\d+) (\d+) (\d+) (\d+)$/);
  if (m && ok) { onEvent(m[1], +m[2], +m[3], +m[4], +m[5]); return; }
  if (line.startsWith('J ')) { try { board.state = JSON.parse(line.slice(2)); } catch {} return; }
  if (line.trim() && process.env.DEBUG === '1') log('[board]', line);
}

function tryOpen(port) {
  let fd;
  try {
    fd = openSync(port, FS.O_RDWR | FS.O_NOCTTY | FS.O_NONBLOCK);
    execFile('stty', ['-f', port, '115200', 'raw', '-echo', '-hupcl', 'clocal'], () => {});
  } catch { return; }
  // another program reading the same port (serial monitor, another relay) steals messages:
  // images arrive incomplete and catches reach the Mac late. Say so once.
  execFile('lsof', ['-t', port], (e, out) => {
    const others = String(out || '').split('\n').filter((p) => p && +p !== process.pid);
    if (others.length) log(`[board] warning: another program also has ${port} open (pid ${others.join(', ')}). Close it, or images and catches will get lost.`);
  });
  const rs = new tty.ReadStream(fd);
  rs.setRawMode(true);
  link = { fd, rs, port };
  board = { enc: 0, asleep: false };
  let buf = '';
  rs.on('data', (d) => {
    buf += d.toString('utf8');
    if (buf.length > 65536) buf = buf.slice(-4096);
    let i;
    while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i).replace(/\r$/, ''); buf = buf.slice(i + 1); onLine(l); }
  });
  rs.on('error', (e) => closeLink(e.code || e.message));
  rs.on('close', () => closeLink('port closed'));
  setTimeout(() => { if (link && link.fd === fd && !ok) send('?'); }, 1500);
  setTimeout(() => { if (link && link.fd === fd && !ok) closeLink(); }, 5000);
}
setInterval(() => {
  if (link) return;
  const ports = readdirSync('/dev').filter((f) => /^cu\.usbmodem/.test(f)).map((f) => '/dev/' + f);
  if (ports.length) tryOpen(ports[0]);
}, 4000);

// every 30 s: time, weather, landscape of the moment, and maybe an encounter
let lastW = '';
setInterval(() => {
  if (!ok || busy) return;
  send('T ' + Math.floor(Date.now() / 1000));
  if (weather() !== lastW) { lastW = weather(); send('W ' + WIDX.indexOf(lastW)); }
  if (board.enc || board.asleep) return;
  sendIdle(false);
  if (!state.nextAt) planNext(Math.max(state.lastEncounter || 0, Date.now() - delay().min * 60000));  // interrupted encounter, or first run
  if (Date.now() >= state.nextAt) encounter('random');
}, 30000);

// ---------------------------------------------------------------- dex (local page) + commands
const MIME = { '.gif': 'image/gif', '.png': 'image/png', '.webp': 'image/webp' };
createServer(async (req, res) => {
  const url = new URL(req.url, 'http://127.0.0.1');
  const json = (o) => { res.writeHead(200, { 'content-type': 'application/json; charset=utf-8' }); res.end(JSON.stringify(o)); };
  if (url.pathname === '/api/force' && req.method === 'POST') return json({ message: await encounter('forced') });
  if (url.pathname === '/api/delay' && req.method === 'POST') {
    const min = +url.searchParams.get('min'), max = +url.searchParams.get('max');
    if (!(min >= 1 && max >= min && max <= 600)) return json({ message: 'min and max in minutes (1 ≤ min ≤ max ≤ 600)' });
    state.delay = { min, max };
    if (!board.enc) planNext();  // new draw right away
    save();
    return json({ message: `Encounters every ${min} to ${max} min`, next: new Date(state.nextAt).toTimeString().slice(0, 5) });
  }
  if (url.pathname === '/api/side' && req.method === 'POST') {
    const s = url.searchParams.get('s');
    if (s !== 'left' && s !== 'right') return json({ message: 's=left or s=right' });
    state.boardSide = s; save(); send('O ' + (s === 'right' ? 'L' : 'R'));
    return json({ message: 'Board on the ' + s + ' of the screen' });
  }
  if (url.pathname === '/api/weather' && req.method === 'POST') {
    const w = url.searchParams.get('w');
    forcedWeather = WIDX.includes(w) ? w : null;
    send('W ' + WIDX.indexOf(weather())); lastIdleKey = ''; if (!board.enc) sendIdle(true);
    return json({ message: `Weather: ${weather()} (${weatherSource()})` });
  }
  if (url.pathname === '/api/test' && req.method === 'POST') { const x = url.searchParams.get('x'); if (x === 'restart') board.enc = 0; send('X ' + x); return json({ message: ok ? 'Sent to the board: ' + x : 'Board not connected.' }); }
  if (url.pathname === '/api/sleep' && req.method === 'POST') {
    const on = url.searchParams.get('on') === '1';
    if (!ok) return json({ message: 'Board not connected.' });
    send('X ' + (on ? 'sleep' : 'wake'));
    return json({ message: on ? 'Night mode requested (refused during a throw animation).' : 'Wake-up requested.' });
  }
  if (url.pathname === '/api/board') { send('Q'); await new Promise((r) => setTimeout(r, 600)); return json(board.state || {}); }
  if (url.pathname === '/api/status') {
    const next = new Date(state.nextAt || Date.now());
    return json({ caught: caughtCount(), total: SPECIES.length, missed: Object.values(state.dex).filter((d) => d.miss && !d.c).length, board: ok, weather: `${weather()} (${weatherSource()})`,
      asleep: !!board.asleep,
      next: board.asleep ? 'asleep' : board.enc ? 'in progress' : next < new Date() ? 'now' : next.toTimeString().slice(0, 5), last: state.last || null,
      boardSide: boardSide(), delay: delay(), encounterAt: state.lastEncounter || 0, inEncounter: !!board.enc,
      orb: pack.orb?.file ? { image: '/pack/' + pack.orb.file, w: pack.orb.width || 32, h: pack.orb.height || 32, n: pack.orb.frames || 1 } : null, dex: url.searchParams.has('short') ? undefined : state.dex });
  }
  if (url.pathname.startsWith('/pack/')) {
    const f = normalize(join(PACK, decodeURIComponent(url.pathname.slice(6))));
    if (!f.startsWith(PACK + sep) || !existsSync(f)) { res.writeHead(404); return res.end(); }
    res.writeHead(200, { 'content-type': MIME[extname(f).toLowerCase()] || 'application/octet-stream', 'cache-control': 'max-age=3600' });
    return res.end(readFileSync(f));
  }
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
  res.end(dexPage(url.searchParams.has('compact')));
}).listen(HTTP_PORT, '127.0.0.1', () => log(`Dex: http://127.0.0.1:${HTTP_PORT}/`));

function dexPage(compact) {
  const esc = (x) => String(x).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  const N = SPECIES.length, D = state.dex;
  const caught = caughtCount(), missed = Object.values(D).filter((d) => d.miss && !d.c).length, shinies = Object.values(D).filter((d) => d.sh).length;
  const pct = N ? caught / N * 100 : 0;
  const byRar = M.RAR.map((r, i) => ({ ...r, tot: SPECIES.filter((s) => s.rar === i).length, got: SPECIES.filter((s) => s.rar === i && D[s.id]?.c).length }));
  const next = new Date(state.nextAt || Date.now());
  const last = state.last;
  const ago = last ? (() => { const m = Math.round((Date.now() - last.at) / 60000); return m < 1 ? 'just now' : m < 60 ? `${m} min ago` : m < 1440 ? `${Math.round(m / 60)} h ago` : `${Math.round(m / 1440)} d ago`; })() : '';
  const cells = SPECIES.filter((s) => D[s.id]?.c || D[s.id]?.miss)
    .sort((a, b) => (D[b.id].last || 0) - (D[a.id].last || 0) || a.id - b.id)
    .map((s) => {
      const d = D[s.id], img = d.sh && s.shinySrc ? s.shinySrc : s.src, col = M.RAR[s.rar].col;
      return `<figure class="${d.c ? 'ok' : 'miss'}${d.sh ? ' sh' : ''}" style="--r:${col}"><img src="/pack/${esc(img)}" loading="lazy" alt=""><figcaption><span class="nm">${esc(s.name)}${d.sh ? ' ✦' : ''}</span><small>#${String(s.id).padStart(4, '0')} · ${d.c ? '×' + d.c : 'missed'}</small></figcaption></figure>`;
    }).join('');
  return `<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Dex · DeskDex</title>
<style>
:root{color-scheme:dark;--bg:#000;--card:#0b0c10;--card2:#15171d;--line:#1b1e26;--txt:#e8eaf0;--mut:#8b91a3;--acc:#6fd3c7;--gold:#ffcf4a;--red:#ff6b6b}
*{box-sizing:border-box}html,body{background:var(--bg)}body{margin:0;color:var(--txt);font:14px/1.4 -apple-system,system-ui,sans-serif;padding:${compact ? '12px' : '28px'};-webkit-font-smoothing:antialiased}
.wrap{max-width:1100px;margin:0 auto}
.hd{display:flex;align-items:baseline;justify-content:space-between;gap:8px;margin-bottom:10px}
h1{font-size:${compact ? '17px' : '24px'};margin:0;letter-spacing:.2px}.big{font-variant-numeric:tabular-nums;font-weight:700;font-size:${compact ? '17px' : '24px'}}.big small{color:var(--mut);font-weight:500;font-size:.65em}
.bar{height:8px;border-radius:99px;background:var(--card2);overflow:hidden;margin:2px 0 4px}.bar i{display:block;height:100%;width:${pct.toFixed(2)}%;min-width:${caught ? '4px' : '0'};background:linear-gradient(90deg,var(--acc),#9be8a0);border-radius:99px}
.pc{color:var(--mut);font-size:11px;font-variant-numeric:tabular-nums}
.stats{display:grid;grid-template-columns:repeat(3,1fr);gap:6px;margin:10px 0}.st{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:7px 9px}.st b{display:block;font-size:${compact ? '16px' : '20px'};font-variant-numeric:tabular-nums}.st span{color:var(--mut);font-size:11px}
.rar{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:8px 10px;margin-bottom:10px}.rr{display:grid;grid-template-columns:${compact ? '78px' : '110px'} 1fr 64px;align-items:center;gap:8px;font-size:11.5px;padding:2px 0}.rr .b{height:5px;border-radius:9px;background:var(--card2);overflow:hidden}.rr .b i{display:block;height:100%;border-radius:9px}.rr .n{text-align:right;color:var(--mut);font-variant-numeric:tabular-nums}
.last{display:flex;gap:10px;align-items:center;background:var(--card);border:1px solid var(--line);border-radius:10px;padding:8px 10px;margin-bottom:10px}.last img{width:46px;height:46px;object-fit:contain;image-rendering:pixelated}.last .t{font-size:11px;color:var(--mut)}.last .nm{font-weight:650}
.info{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:12px}.chip{background:var(--card);border:1px solid var(--line);border-radius:99px;padding:3px 9px;font-size:11px;color:var(--mut)}.chip b{color:var(--txt);font-weight:600}.chip.on b{color:var(--acc)}.chip.off b{color:var(--red)}
.tabs{display:flex;gap:4px;margin:0 0 8px}.tabs button{flex:1;background:var(--card);color:var(--mut);border:1px solid var(--line);border-radius:8px;padding:5px 0;font:inherit;font-size:11.5px;cursor:pointer}.tabs button.on{background:var(--card2);color:var(--txt);border-color:#3a4155}
.g{display:grid;grid-template-columns:repeat(auto-fill,minmax(${compact ? '92px' : '128px'},1fr));gap:${compact ? '6px' : '10px'}}
figure{margin:0;background:var(--card);border:1px solid var(--line);border-top:2px solid var(--r);border-radius:10px;padding:${compact ? '6px 4px' : '10px'};text-align:center}
figure img{height:${compact ? '50px' : '72px'};max-width:100%;object-fit:contain;image-rendering:pixelated}figcaption{margin-top:4px;line-height:1.25}.nm{display:block;font-size:${compact ? '10px' : '12px'};white-space:nowrap;overflow:hidden;text-overflow:ellipsis}figcaption small{color:var(--mut);font-size:${compact ? '9.5px' : '11px'}}
figure.miss img{filter:brightness(0) invert(.25);opacity:.7}figure.miss{border-top-color:var(--line)}figure.sh .nm{color:var(--gold)}
.empty{color:var(--mut);text-align:center;padding:30px 0}.foot{margin-top:12px;text-align:center}.foot a{color:var(--acc);font-size:12px;text-decoration:none}
::-webkit-scrollbar{width:8px}::-webkit-scrollbar-thumb{background:#1f222b;border-radius:9px}
</style>
<div class="wrap">
<div class="hd"><h1>Dex</h1><div class="big">${caught}<small> / ${N}</small></div></div>
<div class="bar"><i></i></div><div class="pc">${pct < 1 && caught ? pct.toFixed(2) : pct.toFixed(1)}% complete</div>
<div class="stats"><div class="st"><b>${caught}</b><span>caught</span></div><div class="st"><b>${missed}</b><span>missed</span></div><div class="st"><b style="color:var(--gold)">${shinies}</b><span>shiny ✦</span></div></div>
${last ? `<div class="last">${last.image ? `<img src="${esc(last.image)}" alt="">` : ''}<div><div class="t">Last catch · ${ago}</div><div class="nm">${esc(last.name)}${last.shiny ? ' ✦' : ''}</div><div class="t">${esc(last.rarity || '')}${last.isNew ? ' · new' : ''}</div></div></div>` : ''}
<div class="info"><span class="chip ${ok ? 'on' : 'off'}">Board <b>${ok ? 'connected' : 'not connected'}</b></span><span class="chip">Weather <b>${esc(weather())}</b></span><span class="chip">Next encounter <b>${board.enc ? 'in progress' : next < new Date() ? 'any moment' : 'around ' + next.toTimeString().slice(0, 5)}</b> <span style="opacity:.6">(${delay().min}–${delay().max} min)</span></span></div>
<div class="rar">${byRar.filter((r) => r.tot).map((r) => `<div class="rr"><span style="color:${r.col}">${r.n}</span><span class="b"><i style="width:${r.tot ? (r.got / r.tot * 100).toFixed(1) : 0}%;min-width:${r.got ? '3px' : '0'};background:${r.col}"></i></span><span class="n">${r.got} / ${r.tot}</span></div>`).join('')}</div>
<div class="tabs"><button class="on" data-f="all">All</button><button data-f="ok">Caught</button><button data-f="miss">Missed</button><button data-f="sh">Shiny</button></div>
<div class="g" id="g">${cells || '<p class="empty">Nothing yet: wait for an encounter on the board.</p>'}</div>
${compact ? '<div class="foot"><a href="/?open=1">Open the full dex ↗</a> &nbsp;·&nbsp; <a href="/?settings=1">Animation settings</a></div>' : ''}
</div>
<script>
const g=document.getElementById('g');
document.querySelector('.tabs').addEventListener('click',e=>{const b=e.target.closest('button');if(!b)return;document.querySelectorAll('.tabs button').forEach(x=>x.classList.toggle('on',x===b));const f=b.dataset.f;
 g.querySelectorAll('figure').forEach(el=>{el.style.display=f==='all'||el.classList.contains(f)?'':'none'})});
setTimeout(()=>location.reload(),30000);
</script></html>`;
}

log('DeskDex relay started (saves: ' + SAVE + ')');
