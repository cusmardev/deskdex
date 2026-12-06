#!/usr/bin/env node
// Builds the starter pack (100% original creatures) from the prototype's generator.
//   node tools/make-starter-pack.mjs [count]      (default: 1024, max 1024)
// Writes pack/creatures/*.gif, pack/shiny/*.gif, pack/orb/orb.png and pack/pack.json.
// Every creature is drawn by code (body shape, ears, horns, wings, colors picked from a
// seed): nothing is copied from an existing game. Running it again gives exactly the same pack.
// Needs: Node 18+ and Python 3 with Pillow (pip3 install pillow).
import { readFileSync, writeFileSync, mkdirSync, rmSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const PACK = join(ROOT, 'pack');
const N = Math.max(1, Math.min(1024, Number(process.argv[2]) || 1024));

// ---------------------------------------------------------------- code taken from the prototype
const L = readFileSync(join(ROOT, 'proto', 'creature-hunt.html'), 'utf8').split('\n');
const find = (p, from = 0) => { const i = L.findIndex((l, k) => k >= from && l.startsWith(p)); if (i < 0) throw new Error('prototype: "' + p + '" not found'); return i; };
const blk = (a, b) => L.slice(a, b).join('\n');
const src = [
  blk(find('const clamp='), find('const BAYER=')),
  blk(find('const BASE_TYPES='), find('const BIOMES=')),
  blk(find('const WEATHERS='), find('const WEATHERS=') + 1),
  blk(find('const SYL='), find('function procSprite')),
  'TYPES={};for(const[k,v]of Object.entries(BASE_TYPES))TYPES[k]={...v,key:k};',
  'return {BASE_TYPES,makeProcSpecies,buildSprite};',
].join('\n');
// tiny canvas: buildSprite only uses createImageData / putImageData
const document = { createElement: () => { const c = { width: 0, height: 0, px: null };
  c.getContext = () => ({ createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }), putImageData: (img) => { c.px = img; } });
  return c; } };
const P = new Function('document', 'let TYPES;\n' + src)(document);

// ---------------------------------------------------------------- drawing
const species = P.makeProcSpecies().slice(0, N);
const rgba = (sp, shiny, blink) => Buffer.from(P.buildSprite(sp, shiny, blink).px.data).toString('base64');
const slug = (s) => s.toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/[^a-z0-9]+/g, '-');
const RKEYS = ['common', 'uncommon', 'rare', 'epic', 'legendary'];

const jobs = species.map((sp) => ({ f: slug(sp.name) + '.gif',
  n: [rgba(sp, false, false), rgba(sp, false, true)], s: [rgba(sp, true, false), rgba(sp, true, true)] }));

for (const d of ['creatures', 'shiny', 'orb']) { rmSync(join(PACK, d), { recursive: true, force: true }); mkdirSync(join(PACK, d), { recursive: true }); }
const tmp = join(PACK, '.work.json');
writeFileSync(tmp, JSON.stringify(jobs));
// GIF encoding + drawn orb, with Pillow
execFileSync('python3', ['-I', '-c', String.raw`
import base64, json, sys
from PIL import Image
pack, data = sys.argv[1], json.load(open(sys.argv[2]))
def px(f): return list(zip(*[iter(f.tobytes())] * 4))
def img(b): return Image.frombytes('RGBA', (40, 40), base64.b64decode(b))
def gif(frames, path):
    # 2 frames: eyes open 3.2 s, blink 0.12 s (like the prototype)
    fr = [f.convert('RGBA') for f in frames]
    pal = []
    for f in fr:
        for c in px(f):
            if c[3] and c[:3] not in pal: pal.append(c[:3])
    pal = pal[:255]
    out = []
    for f in fr:
        p = Image.new('P', f.size, 0)
        p.putpalette([0, 0, 0] + [v for c in pal for v in c] + [0] * (3 * (255 - len(pal))))
        p.putdata([pal.index(c[:3]) + 1 if c[3] and c[:3] in pal else 0 for c in px(f)])
        out.append(p)
    out[0].save(path, save_all=True, append_images=out[1:], duration=[3200, 120], loop=0, transparency=0, disposal=2, optimize=False)
for j in data:
    gif([img(b) for b in j['n']], f"{pack}/creatures/{j['f']}")
    gif([img(b) for b in j['s']], f"{pack}/shiny/{j['f']}")
# original orb: turquoise glass sphere, tilted gold ring, highlight (3 states: normal, dark, gold)
S, R = 32, 11
def orb(kind):
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); px = im.load(); c = (S - 1) / 2
    body = {'n': (64, 190, 220), 'dark': (54, 70, 92), 'gold': (255, 206, 86)}[kind]
    rim = {'n': (14, 40, 62), 'dark': (18, 22, 34), 'gold': (110, 70, 16)}[kind]
    band = {'n': (255, 204, 70), 'dark': (120, 104, 64), 'gold': (255, 244, 190)}[kind]
    mix = lambda a, b, t: tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))
    for y in range(S):
        for x in range(S):
            dx, dy = x - c, y - c; d2 = dx * dx + dy * dy
            if d2 <= R * R:
                col = body
                s = -(dx + dy) / (2 * R)
                if s > .45: col = mix(col, (255, 255, 255), .35)
                elif s < -.35: col = mix(col, (0, 10, 40), .35)
                if abs(dy + dx * .45) < 1.6: col = band
                px[x, y] = col + (255,)
            elif d2 <= (R + 1.6) ** 2:
                px[x, y] = rim + (255,)
    if kind != 'dark':
        for (x, y) in [(10, 9), (11, 9), (12, 9), (10, 10), (10, 11), (11, 10)]: px[x, y] = (255, 255, 255, 255)
    return im
sheet = Image.new('RGBA', (S * 3, S), (0, 0, 0, 0))
for i, k in enumerate(['n', 'dark', 'gold']): sheet.paste(orb(k), (i * S, 0))
sheet.save(f"{pack}/orb/orb.png")
`, PACK, tmp], { stdio: 'inherit' });
rmSync(tmp);

// ---------------------------------------------------------------- pack.json
const types = {};
for (const [k, t] of Object.entries(P.BASE_TYPES)) types[k] = { name: t.n, color: t.col };
const pack = {
  name: 'Starter pack',
  license: 'Creatures generated by the project code, under the same MIT license as the rest of the repository.',
  orb: { file: 'orb/orb.png', width: 32, height: 32, frames: 3 },
  types,
  creatures: species.map((sp, i) => ({
    id: sp.id, name: sp.name, file: 'creatures/' + jobs[i].f, shiny: 'shiny/' + jobs[i].f,
    types: sp.types, rarity: RKEYS[sp.rar], activity: sp.act,
    ...(sp.cond ? { legend: { period: sp.cond.p, weather: sp.cond.w } } : {}),
  })),
};
writeFileSync(join(PACK, 'pack.json'), JSON.stringify(pack, null, 2) + '\n');
const byR = RKEYS.map((r) => `${pack.creatures.filter((c) => c.rarity === r).length} ${r}`).join(' · ');
console.log(`Starter pack: ${pack.creatures.length} creatures (${byR}) → ${PACK}`);
if (!existsSync(join(PACK, 'orb', 'orb.png'))) process.exit(1);
