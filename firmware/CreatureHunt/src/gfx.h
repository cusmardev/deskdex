// Tiny portable drawing engine (RGB565) — used by the board AND the simulator.
#pragma once
#include <stdint.h>

namespace dc {

constexpr int W = 320;  // landscape
constexpr int H = 172;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t hex(uint32_t c) { return rgb((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF); }

uint16_t lerpColor(uint16_t a, uint16_t b, int t255);  // t=0 -> a, 255 -> b

class Canvas {
 public:
  explicit Canvas(uint16_t* buf) : px(buf) {}
  uint16_t* px;

  void clear(uint16_t c);
  inline void pixel(int x, int y, uint16_t c) {
    if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) px[y * W + x] = c;
  }
  void fillRect(int x, int y, int w, int h, uint16_t c);
  void rect(int x, int y, int w, int h, uint16_t c);
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c);
  void fillCircle(int cx, int cy, int r, uint16_t c);
  void fillEllipse(int cx, int cy, int rx, int ry, uint16_t c);
  void line(int x0, int y0, int x1, int y1, uint16_t c);
  // Darkens the whole area (amount 0..255, 255 = black)
  void darken(int x, int y, int w, int h, int amount);

  // 5x7 pixel text (UTF-8 accepted, accents stripped, lowercase -> uppercase)
  int text(int x, int y, const char* s, int scale, uint16_t c);
  void textCentered(int cx, int y, const char* s, int scale, uint16_t c);
  // Outlined text (readable on any background)
  void textOutlined(int x, int y, const char* s, int scale, uint16_t c, uint16_t outline);
  static int textWidth(const char* s, int scale);
};

// UTF-8 decoding -> glyph code (0..127). Advances the pointer.
uint8_t nextGlyph(const char*& s);

}  // namespace dc
