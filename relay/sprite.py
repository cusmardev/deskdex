#!/usr/bin/env python3
"""Prepares a pack image for the board (called by relay.mjs).

  python3 sprite.py creature <file.gif> <r,g,b tint> <hue shift in degrees>
  python3 sprite.py sheet    <file.png> <width> <height> <frames>

Output (JSON on stdout): {w, h, durs:[ms...], pal:[[r,g,b]...], frames:[hex...]}
- palette index 0 is transparency; 255 colors at most;
- the creature is cropped, scaled like in the prototype (x2, x1.5 or x1, 140x112 max)
  and reduced to 8 frames at most (durations are merged) to fit in the board's memory.
"""
import colorsys
import json
import math
import sys

from PIL import Image, ImageSequence

MAX_FRAMES = 8
MAX_BYTES = 80_000  # frames x width x height (1 byte per pixel on the board)


def rgba_frames(path):
    im = Image.open(path)
    out = []
    for fr in ImageSequence.Iterator(im):
        out.append((fr.convert("RGBA"), max(20, int(fr.info.get("duration", 100) or 100))))
    return out


def sample(frames, n):
    """Keeps n evenly spread frames, adding up the durations of skipped frames."""
    if len(frames) <= n:
        return frames
    out = []
    for k in range(n):
        a = k * len(frames) // n
        b = (k + 1) * len(frames) // n
        out.append((frames[a][0], sum(d for _, d in frames[a:b])))
    return out


def recolor(px, tint, hue):
    r, g, b = px
    if hue:
        h, l, s = colorsys.rgb_to_hls(r / 255, g / 255, b / 255)
        r2, g2, b2 = colorsys.hls_to_rgb((h + hue / 360) % 1, l, min(1, s * 1.2))
        r, g, b = int(r2 * 255), int(g2 * 255), int(b2 * 255)
    return (r * tint[0] // 255, g * tint[1] // 255, b * tint[2] // 255)


def index_frames(frames, tint=(255, 255, 255), hue=0):
    """One palette shared by all frames; index 0 = transparent."""
    w, h = frames[0][0].size
    strip = Image.new("RGBA", (w, h * len(frames)))
    for i, (f, _) in enumerate(frames):
        strip.paste(f, (0, i * h))
    alpha = strip.getchannel("A").point(lambda a: 255 if a >= 128 else 0)
    rgb = strip.convert("RGB")
    colors = rgb.getcolors(maxcolors=1 << 16)
    opaque = None
    if colors is not None:
        mask = alpha.load()
        src = rgb.load()
        opaque = set()
        for y in range(strip.height):
            for x in range(w):
                if mask[x, y]:
                    opaque.add(src[x, y])
                    if len(opaque) > 255:
                        break
            if len(opaque) > 255:
                break
    if opaque is not None and len(opaque) <= 255:
        pal = sorted(opaque)
        lut = {c: i + 1 for i, c in enumerate(pal)}
        src = rgb.load()
        mask = alpha.load()
        data = bytearray(w * strip.height)
        for y in range(strip.height):
            for x in range(w):
                if mask[x, y]:
                    data[y * w + x] = lut[src[x, y]]
    else:
        q = rgb.quantize(255, method=Image.Quantize.MEDIANCUT)
        p = q.getpalette()[: 255 * 3]
        pal = [tuple(p[i : i + 3]) for i in range(0, len(p), 3)]
        qd = q.load()
        mask = alpha.load()
        data = bytearray(w * strip.height)
        for y in range(strip.height):
            for x in range(w):
                if mask[x, y]:
                    data[y * w + x] = qd[x, y] + 1
    pal = [recolor(c, tint, hue) for c in pal]
    n = len(frames)
    return {
        "w": w,
        "h": h,
        "durs": [d for _, d in frames],
        "pal": pal,
        "frames": [bytes(data[i * w * h : (i + 1) * w * h]).hex() for i in range(n)],
    }


def creature(path, tint, hue):
    frames = rgba_frames(path)
    box = None
    for f, _ in frames:
        b = f.getchannel("A").point(lambda a: 255 if a >= 128 else 0).getbbox()
        if b:
            box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    if box:
        frames = [(f.crop(box), d) for f, d in frames]
    w, h = frames[0][0].size
    s = min(2, 112 / h, 140 / w)
    s = math.floor(s * 2) / 2 if s >= 1 else s
    nw, nh = max(1, round(w * s)), max(1, round(h * s))
    if (nw, nh) != (w, h):
        frames = [(f.resize((nw, nh), Image.NEAREST), d) for f, d in frames]
    n = max(1, min(MAX_FRAMES, MAX_BYTES // (nw * nh)))
    return index_frames(sample(frames, n), tint, hue)


def sheet(path, fw, fh, n):
    im = Image.open(path).convert("RGBA")
    cols = max(1, im.width // fw)
    frames = [(im.crop(((i % cols) * fw, (i // cols) * fh, (i % cols) * fw + fw, (i // cols) * fh + fh)), 80) for i in range(n)]
    return index_frames(frames)


if __name__ == "__main__":
    kind = sys.argv[1]
    if kind == "creature":
        tint = tuple(int(v) for v in sys.argv[3].split(","))
        out = creature(sys.argv[2], tint, float(sys.argv[4]))
    else:
        out = sheet(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]))
    json.dump(out, sys.stdout)
