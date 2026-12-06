#include "gfx.h"

#include <stdlib.h>
#include <string.h>

#include "font5x7.h"

namespace dc {

uint16_t lerpColor(uint16_t a, uint16_t b, int t) {
  if (t <= 0) return a;
  if (t >= 255) return b;
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + ((br - ar) * t) / 255;
  int g = ag + ((bg - ag) * t) / 255;
  int bl = ab + ((bb - ab) * t) / 255;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

void Canvas::clear(uint16_t c) {
  for (int i = 0; i < W * H; i++) px[i] = c;
}

void Canvas::fillRect(int x, int y, int w, int h, uint16_t c) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return;
  for (int j = y; j < y + h; j++) {
    uint16_t* row = px + j * W;
    for (int i = x; i < x + w; i++) row[i] = c;
  }
}

void Canvas::rect(int x, int y, int w, int h, uint16_t c) {
  fillRect(x, y, w, 1, c);
  fillRect(x, y + h - 1, w, 1, c);
  fillRect(x, y, 1, h, c);
  fillRect(x + w - 1, y, 1, h, c);
}

// "Pixel" corners: horizontal inset for row j (0 = edge) of a corner of radius r
static int cornerInset(int r, int j) {
  // dy measured at the pixel center, in half-pixels to stay integer
  int dy2 = 2 * r - 2 * j - 1;          // 2*(r - j - 0.5)
  long lim = 4L * r * r - (long)dy2 * dy2;  // (2*dx)^2 <= lim
  int dx = 0;
  while (4L * (dx + 1) * (dx + 1) <= lim) dx++;
  return r - dx;
}

void Canvas::fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  for (int j = 0; j < h; j++) {
    int inset = 0;
    if (j < r) inset = cornerInset(r, j);
    else if (j >= h - r) inset = cornerInset(r, h - 1 - j);
    fillRect(x + inset, y + j, w - 2 * inset, 1, c);
  }
}

void Canvas::fillCircle(int cx, int cy, int r, uint16_t c) { fillEllipse(cx, cy, r, r, c); }

void Canvas::fillEllipse(int cx, int cy, int rx, int ry, uint16_t c) {
  if (rx <= 0 || ry <= 0) return;
  for (int dy = -ry; dy <= ry; dy++) {
    // x^2/rx^2 + y^2/ry^2 <= 1
    long num = (long)rx * rx * ((long)ry * ry - (long)dy * dy);
    int dx = 0;
    while ((long)(dx + 1) * (dx + 1) * ry * ry <= num) dx++;
    fillRect(cx - dx, cy + dy, dx * 2 + 1, 1, c);
  }
}

void Canvas::line(int x0, int y0, int x1, int y1, uint16_t c) {
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    pixel(x0, y0, c);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Canvas::darken(int x, int y, int w, int h, int amount) {
  if (amount <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  int k = 255 - amount;
  for (int j = y; j < y + h; j++) {
    uint16_t* row = px + j * W;
    for (int i = x; i < x + w; i++) {
      uint16_t p = row[i];
      int r = ((p >> 11) & 31) * k / 255;
      int g = ((p >> 5) & 63) * k / 255;
      int b = (p & 31) * k / 255;
      row[i] = (uint16_t)((r << 11) | (g << 5) | b);
    }
  }
}

uint8_t nextGlyph(const char*& s) {
  uint8_t c = (uint8_t)*s;
  if (!c) return 0;
  if (c < 0x80) {
    s++;
    if (c >= 'a' && c <= 'z') c -= 32;
    return c;
  }
  // 2-byte UTF-8 sequences (Latin-1 + oe ligature)
  if ((c & 0xE0) == 0xC0 && s[1]) {
    uint16_t cp = ((c & 0x1F) << 6) | ((uint8_t)s[1] & 0x3F);
    s += 2;
    switch (cp) {
      case 0xE0: case 0xE2: case 0xE4: case 0xC0: case 0xC2: return 'A';
      case 0xE9: case 0xE8: case 0xEA: case 0xEB: case 0xC9: case 0xC8: case 0xCA: return 'E';
      case 0xEE: case 0xEF: case 0xCE: return 'I';
      case 0xF4: case 0xF6: case 0xD4: return 'O';
      case 0xF9: case 0xFB: case 0xFC: case 0xD9: case 0xDB: return 'U';
      case 0xE7: case 0xC7: return 'C';
      case 0x153: case 0x152: return 'E';  // oe ligature (approx.)
      case 0xB0: return 'o';
      default: return '?';
    }
  }
  // other sequences: skip
  s++;
  while ((*s & 0xC0) == 0x80) s++;
  return '?';
}

int Canvas::textWidth(const char* s, int scale) {
  int n = 0;
  while (*s) {
    uint8_t g = nextGlyph(s);
    if (!g) break;
    if (g == '\n') break;
    n++;
  }
  return n ? n * 6 * scale - scale : 0;
}

int Canvas::text(int x, int y, const char* s, int scale, uint16_t c) {
  int x0 = x;
  while (*s) {
    uint8_t g = nextGlyph(s);
    if (!g) break;
    if (g == '\n') { y += 8 * scale; x = x0; continue; }
    const uint8_t* cols = FONT5X7[g & 0x7F];
    for (int i = 0; i < 5; i++) {
      uint8_t col = cols[i];
      for (int j = 0; j < 7; j++) {
        if (col & (1 << j)) {
          if (scale == 1) pixel(x + i, y + j, c);
          else fillRect(x + i * scale, y + j * scale, scale, scale, c);
        }
      }
    }
    x += 6 * scale;
  }
  return x - x0;
}

void Canvas::textCentered(int cx, int y, const char* s, int scale, uint16_t c) {
  text(cx - textWidth(s, scale) / 2, y, s, scale, c);
}

void Canvas::textOutlined(int x, int y, const char* s, int scale, uint16_t c, uint16_t o) {
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++)
      if (dx || dy) text(x + dx * scale, y + dy * scale, s, scale, o);
  text(x, y, s, scale, c);
}

}  // namespace dc
