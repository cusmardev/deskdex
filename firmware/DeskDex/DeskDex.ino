// =====================================================================
//  DeskDex — micro-app for the Waveshare ESP32-C6-Touch-LCD-1.47 board
//
//  The Mac (relay/relay.mjs) picks the encounters, computes the scenery and prepares
//  the pack images; it sends them over the USB cable. The board plays the encounter:
//  alert, reveal, orb throws, catch or flee, and keeps count.
//
//  Link is USB cable ONLY. No WiFi, no Bluetooth.
//  Save: NVS memory, namespace "deskdex".
//  If unplugged during an encounter, it resumes when plugged back in; after 5 min without
//  interaction, the creature is gone (MISSED).
// =====================================================================
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include <Wire.h>
#include <math.h>
#include <sys/time.h>
#include <time.h>

#include "src/gfx.h"
#include "src/types.h"

// ------------------------------------------------------------- Board pins
#define PIN_LCD_SCK 1
#define PIN_LCD_MOSI 2
#define PIN_LCD_CS 14
#define PIN_LCD_DC 15
#define PIN_LCD_RST 22
#define PIN_LCD_BL 23
#define PIN_TP_SDA 18
#define PIN_TP_SCL 19
#define PIN_TP_RST 20
#define PIN_TP_INT 21
#define PIN_BOOT_BTN 8
#define COLOR_BGR 0
#define INVERT_COLORS 1
#define TOUCH_FLIP_X 1
#define TOUCH_FLIP_Y 0
#define PANEL_W 172
#define PANEL_H 320
#define TZ_PARIS "CET-1CEST,M3.5.0,M10.5.0/3"
#define AXS5106L_ADDR 0x63
#define PROTO_VERSION 1

using dc::hex;
using dc::rgb;

Arduino_DataBus* bus = new Arduino_HWSPI(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_MOSI);
Arduino_GFX* gfx = new Arduino_ST7789(bus, PIN_LCD_RST, 0, false, PANEL_W, PANEL_H, 34, 0, 34, 0);

static uint16_t framebuffer[dc::W * dc::H];
static dc::Canvas cv(framebuffer);
static Preferences prefs;

// ------------------------------------------------------------- Screen init (JD9853 vendor sequence)
static void lcdInit() {
  static const uint8_t ops[] = {
      BEGIN_WRITE, WRITE_COMMAND_8, 0x11, END_WRITE, DELAY, 120,
      BEGIN_WRITE,
      WRITE_C8_D16, 0xDF, 0x98, 0x53,
      WRITE_C8_D8, 0xB2, 0x23,
      WRITE_COMMAND_8, 0xB7, WRITE_BYTES, 4, 0x00, 0x47, 0x00, 0x6F,
      WRITE_COMMAND_8, 0xBB, WRITE_BYTES, 6, 0x1C, 0x1A, 0x55, 0x73, 0x63, 0xF0,
      WRITE_C8_D16, 0xC0, 0x44, 0xA4,
      WRITE_C8_D8, 0xC1, 0x16,
      WRITE_COMMAND_8, 0xC3, WRITE_BYTES, 8, 0x7D, 0x07, 0x14, 0x06, 0xCF, 0x71, 0x72, 0x77,
      WRITE_COMMAND_8, 0xC4, WRITE_BYTES, 12, 0x00, 0x00, 0xA0, 0x79, 0x0B, 0x0A, 0x16, 0x79, 0x0B, 0x0A, 0x16, 0x82,
      WRITE_COMMAND_8, 0xC8, WRITE_BYTES, 32,
      0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00,
      0x3F, 0x32, 0x29, 0x29, 0x27, 0x2B, 0x27, 0x28, 0x28, 0x26, 0x25, 0x17, 0x12, 0x0D, 0x04, 0x00,
      WRITE_COMMAND_8, 0xD0, WRITE_BYTES, 5, 0x04, 0x06, 0x6B, 0x0F, 0x00,
      WRITE_C8_D16, 0xD7, 0x00, 0x30,
      WRITE_C8_D8, 0xE6, 0x14,
      WRITE_C8_D8, 0xDE, 0x01,
      WRITE_COMMAND_8, 0xB7, WRITE_BYTES, 5, 0x03, 0x13, 0xEF, 0x35, 0x35,
      WRITE_COMMAND_8, 0xC1, WRITE_BYTES, 3, 0x14, 0x15, 0xC0,
      WRITE_C8_D16, 0xC2, 0x06, 0x3A,
      WRITE_C8_D16, 0xC4, 0x72, 0x12,
      WRITE_C8_D8, 0xBE, 0x00,
      WRITE_C8_D8, 0xDE, 0x02,
      WRITE_COMMAND_8, 0xE5, WRITE_BYTES, 3, 0x00, 0x02, 0x00,
      WRITE_COMMAND_8, 0xE5, WRITE_BYTES, 3, 0x01, 0x02, 0x00,
      WRITE_C8_D8, 0xDE, 0x00,
      WRITE_C8_D8, 0x35, 0x00,
      WRITE_C8_D8, 0x3A, 0x05,
      WRITE_COMMAND_8, 0x2A, WRITE_BYTES, 4, 0x00, 0x22, 0x00, 0xCD,
      WRITE_COMMAND_8, 0x2B, WRITE_BYTES, 4, 0x00, 0x00, 0x01, 0x3F,
      WRITE_C8_D8, 0xDE, 0x02,
      WRITE_COMMAND_8, 0xE5, WRITE_BYTES, 3, 0x00, 0x02, 0x00,
      WRITE_C8_D8, 0xDE, 0x00,
      WRITE_C8_D8, 0x36, (uint8_t)(COLOR_BGR ? 0x08 : 0x00),
      WRITE_COMMAND_8, (uint8_t)(INVERT_COLORS ? 0x21 : 0x20),
      END_WRITE,
      DELAY, 10,
      BEGIN_WRITE, WRITE_COMMAND_8, 0x29, END_WRITE,
  };
  bus->batchOperation(ops, sizeof(ops));
}

static void pushFrame() {
  static uint16_t strip[PANEL_W * 16];
  for (int y0 = 0; y0 < PANEL_H; y0 += 16) {
    int rows = PANEL_H - y0 < 16 ? PANEL_H - y0 : 16;
    for (int r = 0; r < rows; r++) {
      int py = y0 + r;
      uint16_t* dst = strip + r * PANEL_W;
      for (int px = 0; px < PANEL_W; px++) dst[px] = framebuffer[(PANEL_W - 1 - px) * dc::W + py];
    }
    gfx->draw16bitRGBBitmap(0, y0, strip, PANEL_W, rows);
  }
}

// ------------------------------------------------------------- Touch
static volatile bool touchIrq = false;
static void IRAM_ATTR onTouchIrq() { touchIrq = true; }
static bool touchDown = false;
static uint32_t lastTouchSeenMs = 0, touchStartMs = 0;
static int tx0 = 0, ty0 = 0, tx1 = 0, ty1 = 0;

static bool touchRead(int& x, int& y) {
  Wire.beginTransmission(AXS5106L_ADDR);
  Wire.write(0x01);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint16_t)AXS5106L_ADDR, (size_t)14) != 14) return false;
  uint8_t d[14];
  Wire.readBytes(d, 14);
  if (d[1] == 0) return false;
  int rx = ((d[2] & 0x0F) << 8) | d[3];
  int ry = ((d[4] & 0x0F) << 8) | d[5];
  int px = TOUCH_FLIP_X ? (PANEL_W - 1 - rx) : rx;  // panel coordinates (portrait)
  int py = TOUCH_FLIP_Y ? (PANEL_H - 1 - ry) : ry;
  x = py;                                           // -> landscape, same rotation as the display
  y = PANEL_W - 1 - px;
  return true;
}
static void touchInit() {
  Wire.begin(PIN_TP_SDA, PIN_TP_SCL, 400000);
  pinMode(PIN_TP_RST, OUTPUT);
  digitalWrite(PIN_TP_RST, LOW);
  delay(200);
  digitalWrite(PIN_TP_RST, HIGH);
  delay(300);
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  attachInterrupt(PIN_TP_INT, onTouchIrq, FALLING);
}
// Gestures: TOUCH_TAP when the finger lifts without moving much, TOUCH_SWIPE_RIGHT for a
// left-to-right swipe (night mode).
enum { TOUCH_NONE, TOUCH_TAP, TOUCH_SWIPE_RIGHT };
static const int SWIPE_MIN_PX = 60;
static int touchGesture() {
  uint32_t now = millis();
  if (touchIrq || touchDown) {
    touchIrq = false;
    int x, y;
    if (touchRead(x, y)) {
      if (!touchDown) { touchDown = true; touchStartMs = now; tx0 = x; ty0 = y; }
      tx1 = x; ty1 = y;
      lastTouchSeenMs = now;
    }
  }
  if (touchDown && now - lastTouchSeenMs > 90) {
    touchDown = false;
    int dx = tx1 - tx0, dy = ty1 - ty0;
    if (dx >= SWIPE_MIN_PX && dx > abs(dy) * 3 / 2) return TOUCH_SWIPE_RIGHT;
    if (abs(dx) < 30 && abs(dy) < 30 && now - touchStartMs < 800) return TOUCH_TAP;
  }
  return TOUCH_NONE;
}

// ------------------------------------------------------------- Small helpers
static inline float frand() { return (esp_random() & 0xFFFFFF) / 16777216.0f; }
static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline uint16_t blend(uint16_t a, uint16_t b, int t255) { return dc::lerpColor(a, b, t255); }
struct Rng {  // same generator as the proto (mulberry32)
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed) {}
  float operator()() {
    s += 0x6D2B79F5;
    uint32_t t = s;
    t = (t ^ (t >> 15)) * (t | 1);
    t ^= t + (t ^ (t >> 7)) * (t | 61);
    return ((t ^ (t >> 14)) >> 0) / 4294967296.0f;
  }
};
static void blendRect(int x, int y, int w, int h, uint16_t c, int a255) {
  for (int yy = y < 0 ? 0 : y; yy < y + h && yy < dc::H; yy++)
    for (int xx = x < 0 ? 0 : x; xx < x + w && xx < dc::W; xx++) framebuffer[yy * dc::W + xx] = blend(framebuffer[yy * dc::W + xx], c, a255);
}
static void blendEllipse(int cx, int cy, int rx, int ry, uint16_t c, int a255) {
  for (int yy = -ry; yy <= ry; yy++) {
    int hw = (int)roundf(rx * sqrtf(fmaxf(0, 1 - (float)(yy * yy) / (ry * ry))));
    blendRect(cx - hw, cy + yy, hw * 2 + 1, 1, c, a255);
  }
}
static inline void lp(float x, float y, uint16_t c) { cv.fillRect((int)roundf(x) * 2, (int)roundf(y) * 2, 2, 2, c); }  // "low-res" point
static void sparkle(int x, int y, int r, uint16_t c, int u) {
  cv.fillRect(x - r * u, y, (2 * r + 1) * u, u, c);
  cv.fillRect(x, y - r * u, u, (2 * r + 1) * u, c);
}
// text with dark outline, aligned (0 left, 1 center, 2 right)
static void txt(const char* s, int x, int y, int sc, uint16_t c, int align = 0) {
  int w = dc::Canvas::textWidth(s, sc);
  if (align == 1) x -= w / 2;
  if (align == 2) x -= w;
  cv.textOutlined(x, y, s, sc, c, hex(0x0c0e18));
}

// ------------------------------------------------------------- World (sent by the Mac)
static const char* const BIOMES[] = {"meadow", "forest", "lake", "beach", "desert", "volcano", "mountain", "snow", "swamp", "ruins", "cave", "sky", "plateau"};
enum { B_MEADOW, B_FOREST, B_LAKE, B_BEACH, B_DESERT, B_VOLCANO, B_MOUNTAIN, B_SNOW, B_SWAMP, B_RUINS, B_CAVE, B_SKY, B_PLATEAU, NUM_BIOMES };
enum { W_SUN, W_CLOUDS, W_RAIN, W_STORM, W_SNOW, W_FOG };
static const uint32_t RAR_COL[5] = {0xd4d7da, 0x7fd88a, 0x6fb3ff, 0xc58bff, 0xffcf4a};
static const float RAR_CATCH[5] = {.65f, .45f, .28f, .14f, .06f};
static const uint32_t GROUND_COL[NUM_BIOMES] = {0x60aa50, 0x408746, 0xdcc891, 0xe8d4a0, 0xe2b878, 0x643a2e, 0x8c8273, 0xe8f0f8, 0x486040, 0x645a73, 0x463e4e, 0xf0f4fc, 0x8cbe64};
static const uint32_t SKY_FALLBACK[4][2] = {{0xe48a72, 0xf6c39a}, {0x5aa6ec, 0xbfe3ff}, {0xf08a5d, 0xffd08a}, {0x070b22, 0x1a2149}};

static uint16_t bg[160 * 86];
static bool bgValid = false;
static int bgRows = 0;
static int bgBiome = 0, weather = W_SUN;
static uint16_t tuftBase = hex(0x2f6a2a), tuftTip = hex(0x9ad48a);
static int dexCaught = 0, dexTotal = 0;
static bool macOnRight = true;  // the board sits left of the Mac by default

static uint8_t creatureBuf[80000];
static uint8_t orbBuf[64 * 64 * 2];
static Slot slots[2] = {{creatureBuf, sizeof(creatureBuf)}, {orbBuf, sizeof(orbBuf)}};

static int frameAt(const Slot& s, uint32_t ms) {
  if (s.n <= 1 || !s.totalMs) return 0;
  uint32_t x = ms % s.totalMs;
  for (int i = 0; i < s.n; i++) { if (x < s.durs[i]) return i; x -= s.durs[i]; }
  return 0;
}
// mode: 0 color, 1 black silhouette, 2 white, 3 dark (spent orb), 4 golden
static void blit(const Slot& s, int f, float cx, float bottom, float scale, int mode) {
  if (!s.ready || scale <= 0.02f) return;
  int dw = (int)roundf(s.w * scale), dh = (int)roundf(s.h * scale);
  int x0 = (int)roundf(cx - dw / 2.0f), y0 = (int)roundf(bottom - dh);
  const uint8_t* fr = s.data + (uint32_t)f * s.w * s.h;
  uint16_t sil = hex(0x0b0c14), wh = hex(0xffffff), dark = hex(0x0a0e1e), gold = hex(0xffd250);
  for (int y = 0; y < dh; y++) {
    int py = y0 + y;
    if (py < 0 || py >= dc::H) continue;
    int sy = y * s.h / dh;
    for (int x = 0; x < dw; x++) {
      int px = x0 + x;
      if (px < 0 || px >= dc::W) continue;
      uint8_t v = fr[sy * s.w + x * s.w / dw];
      if (!v) continue;
      uint16_t c = s.pal[v];
      if (mode == 1) c = sil;
      else if (mode == 2) c = wh;
      else if (mode == 3) c = blend(c, dark, 140);
      else if (mode == 4) c = blend(c, gold, 115);
      framebuffer[py * dc::W + px] = c;
    }
  }
}

// same with rotation (the orb spinning in flight); cx, cy = center
static void blitRot(const Slot& s, int f, float cx, float cy, float scale, int mode, float ang) {
  if (!s.ready || scale <= 0.02f) return;
  const uint8_t* fr = s.data + (uint32_t)f * s.w * s.h;
  float c = cosf(ang), sn = sinf(ang), inv = 1.0f / scale;
  int R = (int)ceilf(sqrtf((float)(s.w * s.w + s.h * s.h)) * scale / 2) + 1;
  uint16_t dark = hex(0x0a0e1e), gold = hex(0xffd250);
  for (int dy = -R; dy <= R; dy++) {
    int py = (int)roundf(cy) + dy;
    if (py < 0 || py >= dc::H) continue;
    for (int dx = -R; dx <= R; dx++) {
      int px = (int)roundf(cx) + dx;
      if (px < 0 || px >= dc::W) continue;
      int u = (int)floorf((c * dx + sn * dy) * inv + s.w / 2.0f), v = (int)floorf((-sn * dx + c * dy) * inv + s.h / 2.0f);
      if (u < 0 || v < 0 || u >= s.w || v >= s.h) continue;
      uint8_t k = fr[v * s.w + u];
      if (!k) continue;
      uint16_t col = s.pal[k];
      if (mode == 3) col = blend(col, dark, 140);
      else if (mode == 4) col = blend(col, gold, 115);
      framebuffer[py * dc::W + px] = col;
    }
  }
}

// ------------------------------------------------------------- Encounter
static const float DUR[] = {0, 1.9f, 1.2f, 0, .55f, .35f, .4f, 0, 3.6f, .6f, 2.6f};
static const uint32_t LEAVE_AFTER_S = 300;

static const uint32_t SAVE_MAGIC = 0xC4A55E01;
static Save sv;

static Phase phase = IDLE;
static uint32_t t0 = 0;           // phase start (millis)
static uint32_t lastTapMs = 0;
static bool success = false, timeoutFlee = false, isNew = false;
static int shakes = 0;
static struct { const char* a; char b[24]; uint32_t until; } msgBox = {nullptr, "", 0};
static bool resumePending = false;
static uint32_t bootMs = 0;

static bool timeValid() { return time(nullptr) > 1700000000; }
static uint32_t nowEpoch() { return (uint32_t)time(nullptr); }

static void saveNow() { prefs.putBytes("s", &sv, sizeof(sv)); }

static void pushEvent(char kind, uint16_t id, uint8_t shiny, uint8_t extra) {
  int slot = -1;
  for (int i = 0; i < 8; i++) if (!sv.out[i].used) { slot = i; break; }
  if (slot < 0) {  // full: overwrite the oldest
    slot = 0;
    for (int i = 1; i < 8; i++) if (sv.out[i].seq < sv.out[slot].seq) slot = i;
  }
  Ev& e = sv.out[slot];
  e.seq = sv.nextSeq++;
  e.kind = kind; e.id = id; e.shiny = shiny; e.extra = extra; e.used = 1;
  Serial.printf("%c %u %u %u %u\n", kind, (unsigned)e.seq, id, shiny, extra);
}
static void resendEvents() {
  for (int i = 0; i < 8; i++)
    if (sv.out[i].used) Serial.printf("%c %u %u %u %u\n", sv.out[i].kind, (unsigned)sv.out[i].seq, sv.out[i].id, sv.out[i].shiny, sv.out[i].extra);
}

static void setPhase(Phase p) {
  Phase prev = phase;
  phase = p;
  t0 = millis();
  Enc& e = sv.enc;
  switch (p) {
    case REVEAL:
      e.revealed = 1;
      pushEvent('V', e.id, e.shiny, 0);
      saveNow();
      break;
    case READY:
      if (prev == REVEAL) { lastTapMs = millis(); e.lastTapEpoch = timeValid() ? nowEpoch() : 0; saveNow(); }
      break;
    case THROW:
      e.balls--;
      success = frand() < RAR_CATCH[e.rar];
      shakes = success ? 3 : (int)(frand() * 3);
      saveNow();
      break;
    case CAUGHT:
      isNew = false;
      pushEvent('C', e.id, e.shiny, 3 - e.balls);
      break;
    case BREAK:
      if (e.balls > 0) {
        msgBox.a = "MISSED!";
        snprintf(msgBox.b, sizeof(msgBox.b), "%d ORB%s LEFT", e.balls, e.balls > 1 ? "S" : "");
        msgBox.until = millis() + 1800;
      }
      break;
    case FLEE:
      pushEvent('M', e.id, e.shiny, timeoutFlee ? 1 : 0);
      break;
    case IDLE:
      e.active = 0;
      saveNow();
      Serial.println("N 0 0 0");  // the Mac sends back the current scenery
      break;
    default: break;
  }
  if (p == CAUGHT || p == FLEE) { e.active = 0; saveNow(); e.active = 1; }  // if unplugged now, the encounter is closed
}

static void startEncounter(uint16_t id, int rar, int shiny, int biome, const char* name) {
  Enc& e = sv.enc;
  memset(&e, 0, sizeof(e));
  e.active = 1; e.id = id; e.rar = constrain(rar, 0, 4); e.shiny = shiny ? 1 : 0;
  e.biome = constrain(biome, 0, NUM_BIOMES - 1); e.balls = 3;
  strncpy(e.name, name, sizeof(e.name) - 1);
  timeoutFlee = false;
  msgBox.until = 0;
  resumePending = false;
  setPhase(ALERT);
  saveNow();
}

static bool night = false;
static void setNight(bool on);
static void tap() {
  if (night) { setNight(false); return; }  // asleep: the first touch only wakes the board
  lastTapMs = millis();
  if (sv.enc.active && timeValid()) sv.enc.lastTapEpoch = nowEpoch();
  if (phase == READY) setPhase(THROW);
  else if (phase == FLEE) setPhase(IDLE);
  if (phase == READY || phase == THROW) saveNow();
}

static uint32_t secondsSinceTap() {
  if (timeValid() && sv.enc.lastTapEpoch) return nowEpoch() - sv.enc.lastTapEpoch;
  return (millis() - lastTapMs) / 1000;
}

// ------------------------------------------------------------- Night mode (swipe left to right)
// Screen off, no encounters: the Mac sends no creature while the board sleeps.
// An encounter in progress is paused and resumes with a fresh 5 minutes on wake.
static const int BL_ON = 220;
static const uint32_t NIGHT_FADE_MS = 1600;
static uint32_t nightAt = 0;
static bool nightDark = false;
static bool canSleep() { return phase == IDLE || phase == READY; }
static void setNight(bool on) {
  if (on == night) return;
  night = on;
  nightAt = millis();
  nightDark = false;
  prefs.putUChar("night", on ? 1 : 0);
  Serial.printf("D %d\n", on ? 1 : 0);
  if (!on) {
    ledcWrite(PIN_LCD_BL, BL_ON);
    if (sv.enc.active) { lastTapMs = millis(); sv.enc.lastTapEpoch = timeValid() ? nowEpoch() : 0; saveNow(); }
  }
}

static void updatePhase() {
  if (night) return;  // everything is frozen at night
  float e = (millis() - t0) / 1000.0f;
  if (resumePending) {  // plugged back in mid-encounter: wait for the Mac's clock to know whether it left
    if (timeValid() || millis() - bootMs > 15000) {
      resumePending = false;
      if (timeValid() && sv.enc.lastTapEpoch && nowEpoch() - sv.enc.lastTapEpoch > LEAVE_AFTER_S) { timeoutFlee = true; setPhase(FLEE); }
    }
    return;
  }
  if (phase == SHAKE) { if (e >= .35f + shakes * .7f) setPhase(success ? CAUGHT : BREAK); return; }
  if (phase == READY) { if (secondsSinceTap() > LEAVE_AFTER_S) { timeoutFlee = true; setPhase(FLEE); } return; }
  if (DUR[phase] > 0 && e >= DUR[phase]) {
    switch (phase) {
      case ALERT: setPhase(REVEAL); break;
      case REVEAL: setPhase(READY); break;
      case THROW: setPhase(ABSORB); break;
      case ABSORB: setPhase(DROP); break;
      case DROP: setPhase(SHAKE); break;
      case BREAK: setPhase(sv.enc.balls > 0 ? READY : FLEE); break;
      case CAUGHT: case FLEE: setPhase(IDLE); break;
      default: break;
    }
  }
}

// ------------------------------------------------------------- Drawing
static const int CX = 112, GY = 74, HY = 50;  // proto landmarks (low-res 160x86)

static void drawBackground() {
  if (bgValid) {
    for (int y = 0; y < 86; y++) {
      uint16_t* d0 = framebuffer + (y * 2) * dc::W;
      uint16_t* d1 = d0 + dc::W;
      const uint16_t* s = bg + y * 160;
      for (int x = 0; x < 160; x++) { d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = s[x]; }
    }
    return;
  }
  // no scenery from the Mac yet: plain sky and ground
  struct tm t; time_t now = time(nullptr); localtime_r(&now, &t);
  int h = timeValid() ? t.tm_hour : 12;
  int P = (h >= 5 && h < 8) ? 0 : (h >= 8 && h < 18) ? 1 : (h >= 18 && h < 21) ? 2 : 3;
  uint16_t top = hex(SKY_FALLBACK[P][0]), bot = hex(SKY_FALLBACK[P][1]);
  for (int y = 0; y < HY * 2; y++) cv.fillRect(0, y, dc::W, 1, blend(top, bot, y * 255 / (HY * 2)));
  uint16_t g = hex(GROUND_COL[bgBiome]);
  for (int y = HY * 2; y < dc::H; y++) cv.fillRect(0, y, dc::W, 1, blend(g, 0, (y - HY * 2) * 80 / (dc::H - HY * 2)));
}

static int periodNow() {
  if (!timeValid()) return 1;
  struct tm t; time_t now = time(nullptr); localtime_r(&now, &t);
  int h = t.tm_hour;
  return (h >= 5 && h < 8) ? 0 : (h >= 8 && h < 18) ? 1 : (h >= 18 && h < 21) ? 2 : 3;
}
static const uint8_t PTINT[4][3] = {{255, 226, 206}, {255, 255, 255}, {255, 206, 190}, {150, 160, 212}};
static uint16_t tinted(uint8_t r, uint8_t g, uint8_t b) {
  const uint8_t* T = PTINT[periodNow()];
  return rgb(r * T[0] / 255, g * T[1] / 255, b * T[2] / 255);
}
static int curBiome() { return sv.enc.active && phase != IDLE ? sv.enc.biome : bgBiome; }

static void drawClouds(float t) {
  static const int N[] = {1, 4, 5, 6, 4, 0};
  static const uint8_t BASE[][3] = {{250, 250, 255}, {250, 250, 255}, {188, 194, 206}, {112, 116, 134}, {226, 232, 242}, {0, 0, 0}};
  int n = N[weather];
  if (!n || curBiome() == B_CAVE) return;
  uint16_t col = tinted(BASE[weather][0], BASE[weather][1], BASE[weather][2]), sh = blend(col, hex(0x282c3c), 56);
  for (int i = 0; i < n; i++) {
    Rng r(i * 31 + 5);
    float rx0 = r() * 160, sp = 2 + r() * 2;
    float x = fmodf(rx0 + t * sp, 210) - 25, y = 6 + r() * 20, s = .8f + r() * .7f;
    for (int pass = 0; pass < 2; pass++) {
      uint16_t c = pass ? col : sh;
      static const float E[4][4] = {{0, 2, 9, 3}, {-5, 1, 5, 3}, {4, -1, 6, 4}, {9, 2, 5, 2.5f}};
      for (auto& q : E) cv.fillEllipse((int)((x + q[0] * s) * 2), (int)((y + q[1] * s + (pass ? 0 : 1)) * 2), (int)(q[2] * s * 2), (int)(q[3] * s * 2), c);
    }
  }
}

static void drawSmoke(float t) {
  if (curBiome() != B_VOLCANO) return;
  for (int i = 0; i < 7; i++) {
    float ph = fmodf(t * .12f + i / 7.0f, 1), x = 44 + sinf(ph * 4 + i) * 2 + ph * 14, y = HY - 26 - ph * 30;
    blendEllipse((int)(x * 2), (int)(y * 2), (int)((1.5f + ph * 4) * 2), (int)((1 + ph * 3) * 2), ph < .15f ? hex(0xffb070) : hex(0x8a8090), (int)((1 - ph) * 140));
  }
}

static void drawTufts(float t) {
  int b = curBiome();
  if (b == B_SKY || b == B_CAVE) return;
  bool alert = phase == ALERT && (millis() - t0) < 1300;
  Rng r(99);
  for (int i = 0; i < 22; i++) {
    float x = r() * 160, y = 76 + r() * 10, h = 3 + r() * 4, p = r() * 6;
    if ((b == B_DESERT || b == B_BEACH) && i % 3) continue;
    float sway = sinf(t * 1.6f + p) * .8f;
    if (alert && fabsf(x - CX) < 22) sway += sinf(t * 40 + p) * 2.2f;
    for (int k2 = -1; k2 <= 1; k2++) {
      int hh = (int)h - (k2 ? 1 : 0);
      for (int k = 0; k < hh; k++) lp(x + k2 * 2 + sway * k / hh, y - k, k >= hh - 1 ? tuftTip : tuftBase);
    }
  }
}

static float boltAt = -9, nextBolt = 3, boltX = 60;
static void drawWeather(float t) {
  if (curBiome() == B_CAVE) return;
  if (weather == W_RAIN || weather == W_STORM) {
    int n = weather == W_STORM ? 110 : 65;
    uint16_t c = tinted(170, 192, 224);
    for (int i = 0; i < n; i++) {
      Rng r(i * 7 + 1);
      float a = r(), b2 = r(), c2 = r(), d2 = r();
      int x = (int)roundf(fmodf(fmodf(a * 190 - t * 30 * (1 + b2 * .3f), 190) + 190, 190) - 10), y = (int)roundf(fmodf(c2 * 86 + t * (140 + d2 * 40), 86));
      lp(x, y, c); lp(x - 1, y + 1, c); lp(x - 1, y + 2, c);
    }
  }
  if (weather == W_SNOW) {
    uint16_t c = tinted(250, 252, 255);
    for (int i = 0; i < 55; i++) {
      Rng r(i * 13 + 3);
      float a = r(), b2 = r();
      float x = fmodf(fmodf(a * 160 + sinf(t + i) * 3 + t * 4, 160) + 160, 160), y = fmodf(b2 * 86 + t * (9 + (i % 3) * 4), 86);
      cv.fillRect((int)x * 2, (int)y * 2, i % 5 == 0 ? 4 : 2, i % 5 == 0 ? 4 : 2, c);
    }
  }
  if (weather == W_FOG)
    for (int b = 0; b < 4; b++)
      for (int x = 0; x < 160; x += 2) {
        int y = (int)roundf(30 + b * 12 + sinf(t * .3f + b) * 2), h = (int)roundf(5 + sinf(x * .08f + t * .5f + b * 2) * 2);
        blendRect(x * 2, y * 2, 4, h * 2, tinted(232, 236, 242), 41);
      }
  if (weather == W_STORM) {
    if (t > nextBolt) { boltAt = t; boltX = 20 + frand() * 120; nextBolt = t + 4 + frand() * 6; }
    float e = t - boltAt;
    if (e < .3f) {
      blendRect(0, 0, dc::W, dc::H, 0xFFFF, (int)((1 - e / .3f) * 140));
      Rng r((uint32_t)(boltX * 100));
      float x = boltX;
      for (int y = 0; y < HY - 4; y++) { x += (r() - .5f) * 2.4f; lp(x, y, hex(0xfff7c0)); }
    }
  }
}

static float encCy = GY - 18;
static void drawParticles(float t) {
  static const int8_t PART[NUM_BIOMES] = {-1, 0, 1, 1, 7, 2, -1, 3, 5, 5, 6, 7, 6};  // leaf bubble ember flake spark wisp glint gust
  int part = PART[sv.enc.biome];
  if (part < 0) return;
  for (int i = 0; i < 7; i++) {
    Rng r(i * 17 + sv.enc.id);
    float a = r(), ph = fmodf(t * .5f + r(), 1), x = 0, y = 0;
    uint16_t c = 0xFFFF;
    switch (part) {
      case 0: x = CX - 22 + a * 44 + sinf(t * 2 + i) * 3; y = encCy - 22 + ph * 34; c = i % 2 ? hex(0x78c85a) : hex(0x50a046); break;
      case 1: x = CX - 18 + a * 36 + sinf(t * 3 + i) * 1.5f; y = GY - 2 - ph * 36; c = hex(0xc8ecff); break;
      case 2: x = CX - 14 + a * 28 + sinf(t * 5 + i); y = GY - 6 - ph * 34; c = ph < .5f ? hex(0xffc850) : hex(0xff6e32); break;
      case 3: x = CX - 24 + a * 48; y = encCy - 20 + ph * 30; c = hex(0xebfaff); break;
      case 5: x = CX - 20 + a * 40 + sinf(t * 1.5f + i) * 4; y = GY - 4 - ph * 40; c = blend(hex(0xc8a0ff), framebuffer[0], (int)(ph * 150)); break;
      case 6: if (ph > .3f) continue; sparkle((int)((CX - 22 + a * 44) * 2), (int)((encCy - 22 + r() * 30) * 2), 1, hex(0xfffbe6), 2); continue;
      case 7: x = CX - 50 + ph * 100; y = encCy - 16 + a * 30; blendRect((int)x * 2, (int)y * 2, 10, 2, hex(0xebfaf5), 150); continue;
      default: continue;
    }
    lp(x, y, c);
  }
}

// orb: pack image if received, otherwise a drawn orb
static void drawOrb(float cx, float cy, int size, int frame, int variant /*0 normal 3 dark 4 golden*/, float ang = 0) {
  const Slot& o = slots[1];
  if (o.ready) {
    float s = (float)size / (o.w > o.h ? o.w : o.h);
    s = s >= 1 ? fmaxf(1, roundf(s * 2) / 2) : 1.0f / ceilf(1 / s);
    int f = ((frame % o.n) + o.n) % o.n;
    if (ang != 0) blitRot(o, f, cx, cy, s, variant, ang);
    else blit(o, f, cx, cy + o.h * s / 2, s, variant);
    return;
  }
  int r = size / 2;
  uint16_t body = variant == 3 ? hex(0x3c5060) : variant == 4 ? hex(0xffd660) : hex(0x58c4e4);
  cv.fillCircle((int)cx, (int)cy, r, hex(0x102234));
  cv.fillCircle((int)cx, (int)cy, r - 2, body);
  cv.fillRect((int)cx - r + 2, (int)cy - 1, 2 * r - 4, 3, variant == 3 ? hex(0x6e603c) : hex(0xffcf4a));
  cv.fillCircle((int)cx, (int)cy, 3, 0xFFFF);
  if (variant != 3) cv.fillRect((int)cx - r / 2, (int)cy - r / 2, 3, 2, 0xFFFF);
}

static void drawCreature(float t) {
  if (!sv.enc.active || phase == IDLE) return;
  float e = (millis() - t0) / 1000.0f;
  float x = CX, y = GY, s = 1;
  int mode = 0;
  bool show = true;
  switch (phase) {
    case ALERT: if (e < 1.6f) show = false; mode = 1; break;
    case REVEAL: mode = e < .7f ? 1 : 0; y -= roundf(sinf(clampf((e - .5f) / .5f, 0, 1) * PI) * 4); break;
    case ABSORB: { float q = e / DUR[ABSORB]; s = 1 - q; mode = 2; y = lerpf(GY, encCy + 8, q); break; }
    case BREAK: { float q = clampf(e / .45f, 0, 1); s = q; mode = q < .6f ? 2 : 0; y = lerpf(encCy + 8, GY, q); break; }
    case FLEE: { float q = clampf(e / 1.6f, 0, 1); x = CX + q * q * 100; y = GY - roundf(fabsf(sinf(q * PI * 3)) * 6); break; }
    case READY: case THROW: break;
    default: show = false;
  }
  if (!show) return;
  Slot& c = slots[0];
  bool have = c.ready && c.forId == sv.enc.id;
  if (!have) {
    // image not arrived (yet): "..." for a few seconds, then a drawn creature
    if (millis() - t0 < 6000 && (phase == READY || phase == REVEAL) && !resumePending) { txt("...", (int)(x * 2), (int)(y * 2) - 40, 2, 0xFFFF, 1); return; }
    uint32_t h = sv.enc.id * 2654435761u;
    uint16_t col = mode == 1 ? hex(0x0b0c14) : mode == 2 ? 0xFFFF : rgb(80 + (h & 127), 80 + ((h >> 8) & 127), 80 + ((h >> 16) & 127));
    int rx = (int)(30 * s), ry = (int)(26 * s);
    if (rx < 1) return;
    encCy = GY - 13;
    cv.fillEllipse((int)(x * 2), (int)(y * 2 - ry), rx, ry, col);
    if (mode == 0) { cv.fillCircle((int)(x * 2) - 10, (int)(y * 2 - ry) - 4, 4, hex(0x181622)); cv.fillCircle((int)(x * 2) + 10, (int)(y * 2 - ry) - 4, 4, hex(0x181622)); }
    return;
  }
  encCy = GY - c.h / 4.0f;
  if (phase == READY || phase == THROW || (phase == REVEAL && mode == 0)) blendEllipse((int)(x * 2), GY * 2 - 2, (int)fminf(c.w * .32f, 60), 3, 0, 77);
  if (sv.enc.rar == 4 && mode == 0)
    for (int i = 0; i < 10; i++) {
      float ang = t * 1.2f + i * PI / 5;
      cv.fillRect((int)(x * 2 + cosf(ang) * c.w * .6f), (int)(encCy * 2 + sinf(ang) * c.h * .35f), 2, 2, i % 2 ? hex(0xffe9a0) : 0xFFFF);
    }
  blit(c, frameAt(c, millis()), x * 2, y * 2, s, mode);
  if (sv.enc.shiny && mode == 0 && phase != FLEE) {
    float q = fmodf(t * .7f, 1);
    if (q < .25f) { Rng r((uint32_t)(t * .7f)); sparkle((int)(x * 2 - c.w * .4f + r() * c.w * .8f), (int)(y * 2 - c.h + r() * c.h * .8f), q < .12f ? 2 : 1, hex(0xfff4b0), 2); }
  }
}

static void drawBall(float t) {
  if (!sv.enc.active) return;
  float e = (millis() - t0) / 1000.0f, tx = CX * 2, ty = encCy * 2, fl = GY * 2 - 16;
  int fps = 12;
  bool spin = slots[1].ready && slots[1].n > 1;
  switch (phase) {
    case THROW: { float q = e / DUR[THROW]; drawOrb(lerpf(28, tx, q), lerpf(190, ty, q) - sinf(q * PI) * 68, 46, spin ? (int)(e * fps) : 0, 0, spin ? 0 : q * 3 * PI); break; }
    case ABSORB: {
      drawOrb(tx, ty, 46, 0, 0);
      float q = e / DUR[ABSORB];
      for (int i = 0; i < 8; i++) { float a = i * PI / 4; sparkle((int)(tx + cosf(a) * (8 + q * 20)), (int)(ty + sinf(a) * (8 + q * 20)), 1, 0xFFFF, 2); }
      break;
    }
    case DROP: { float q = e / DUR[DROP]; float b = q < .7f ? (q / .7f) * (q / .7f) : 1 - sinf((q - .7f) / .3f * PI) * .18f; drawOrb(tx, ty + (fl - ty) * b, 46, 0, 0); break; }
    case SHAKE: {
      int k = (int)floorf((e - .35f) / .7f);
      float lp2 = fmodf(e - .35f, .7f) / .7f;
      bool moving = e > .35f && k < shakes && lp2 < .5f;
      drawOrb(tx + (moving ? sinf(lp2 * 2 * PI * 2) * 6 : 0), fl, 46, spin && moving ? (int)(lp2 * slots[1].n) : 0, 0, !spin && moving ? sinf(lp2 * 2 * PI * 2) * .35f : 0);
      int dots = shakes < (k + (lp2 > .5f ? 1 : 0)) ? shakes : (k + (lp2 > .5f ? 1 : 0));
      for (int i = 0; i < dots; i++) cv.fillRect((int)tx - 12 + i * 10, (int)fl - 38, 6, 6, hex(0xffe28a));
      break;
    }
    case CAUGHT:
      if (e < 1.4f) {
        drawOrb(tx, fl, 46, 0, e < .25f ? 4 : 3);
        if (e < 1.2f) { float q = e / 1.2f; for (int i = 0; i < 8; i++) { float a = i * PI / 4 + .3f; sparkle((int)(tx + cosf(a) * q * 40), (int)(fl + sinf(a) * q * 28), q < .5f ? 2 : 1, i % 2 ? hex(0xffcf4a) : 0xFFFF, 2); } }
      } else if (e < 2.1f) {
        float q = (e - 1.4f) / .7f, dir = macOnRight ? 1 : -1;
        drawOrb(lerpf(tx, dir > 0 ? dc::W + 30 : -30, q * q), lerpf(fl, 60, q) - sinf(q * PI) * 40, 46, spin ? (int)(e * fps) : 0, 0, spin ? 0 : dir * q * 3 * PI);
      }
      break;
    case BREAK:
      if (e < .25f) { float q = e / .25f; for (int i = 0; i < 10; i++) { float a = i * PI / 5; sparkle((int)(tx + cosf(a) * q * 28), (int)(ty + sinf(a) * q * 20), 1, hex(0x9fe8ff), 2); } }
      break;
    case REVEAL:
      if (sv.enc.shiny && e > .7f && e < 1.2f) { float q = (e - .7f) / .5f; for (int i = 0; i < 10; i++) { float a = i * PI / 5; sparkle((int)(CX * 2 + cosf(a) * q * 48), (int)(ty + sinf(a) * q * 36), 2, hex(0xfff1a0), 2); } }
      break;
    default: break;
  }
}

static void drawAlert() {
  if (phase != ALERT) return;
  float e = (millis() - t0) / 1000.0f;
  if (e < .5f) blendRect(0, 0, dc::W, dc::H, 0xFFFF, (int)(fabsf(sinf(e / .5f * PI * 2)) * 255));  // appearance flash: two white flashes
  if (e > .12f && e < 1.3f) {
    int pop = e < .3f ? (int)roundf(sinf((e - .12f) / .18f * PI) * 3) : 0;
    int bx = CX - 5, by = GY - 32 - pop;
    auto R = [](int x, int y, int w, int h, uint16_t c) { cv.fillRect(x * 2, y * 2, w * 2, h * 2, c); };
    R(bx - 1, by - 1, 12, 14, hex(0x0b0c14)); R(bx + 3, by + 13, 3, 2, hex(0x0b0c14));
    R(bx, by, 10, 12, 0xFFFF); R(bx + 4, by + 12, 2, 1, 0xFFFF);
    R(bx + 4, by + 2, 2, 5, hex(0xe8413c)); R(bx + 4, by + 8, 2, 2, hex(0xe8413c));
  }
  if (e >= 1.3f && e < 1.6f) blendRect(0, 0, dc::W, dc::H, 0xFFFF, (int)(fabsf(sinf((e - 1.3f) / .3f * PI * 2)) * 230));
  if (e >= 1.6f) {  // closing iris
    float r = lerpf(200, 0, clampf((e - 1.6f) / .3f, 0, 1));
    for (int y = 0; y < dc::H; y++) {
      float dy = y - 86;
      float hw = r * r - dy * dy;
      if (hw <= 0) { cv.fillRect(0, y, dc::W, 1, 0); continue; }
      int w = (int)sqrtf(hw);
      cv.fillRect(0, y, 160 - w, 1, 0);
      cv.fillRect(160 + w, y, dc::W - 160 - w, 1, 0);
    }
  }
}

static void drawHUD(float t) {
  float e = (millis() - t0) / 1000.0f;
  char buf[48];
  Enc& en = sv.enc;
  bool encOn = en.active && phase != IDLE;
  if (!encOn) {
    if (timeValid()) { struct tm tm; time_t now = time(nullptr); localtime_r(&now, &tm); snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min); txt(buf, 26, 8, 2, 0xFFFF); }
    snprintf(buf, sizeof(buf), "DEX %d", dexCaught);
    txt(buf, 312, 154, 2, hex(0xcfe9ff), 2);
    return;
  }
  bool banner = (phase == REVEAL && e > .7f) || phase == READY || phase == THROW || phase == ABSORB || phase == DROP || phase == SHAKE || phase == BREAK;
  if (banner) {
    int slide = phase == REVEAL ? (int)roundf((1 - clampf((e - .7f) / .25f, 0, 1)) * -46) : 0;
    uint16_t rc = hex(RAR_COL[en.rar]);
    blendRect(0, slide, dc::W, 44, hex(0x0a0c16), 184);
    cv.fillRect(0, slide + 44, dc::W, 2, rc);
    char nm[16]; strncpy(nm, en.name, 14); nm[14] = 0;
    int big = dc::Canvas::textWidth(nm, 3) <= 290 ? 3 : 2;
    txt(nm, 8, slide + (big == 3 ? 5 : 9), big, 0xFFFF);
    if (en.shiny) txt("*", 8 + dc::Canvas::textWidth(nm, big) + 8, slide + 5, 3, hex(0xffcf4a));
    snprintf(buf, sizeof(buf), "#%04u", en.id); txt(buf, 8, slide + 29, 2, hex(0xaab4c8));
    char st[6] = {0}; for (int i = 0; i <= en.rar; i++) st[i] = '*';
    txt(st, 312, slide + 29, 2, rc, 2);
    for (int i = 0; i < 3; i++) drawOrb(6 + i * 40 + 18, dc::H - 4 - 16, 36, 0, i < en.balls ? 0 : 3);
    if (msgBox.a && millis() < msgBox.until) { txt(msgBox.a, 160, 82, 3, hex(0xff8a7a), 1); txt(msgBox.b, 160, 110, 2, 0xFFFF, 1); }
    else if (phase == READY) {
      int left = (int)LEAVE_AFTER_S - (int)secondsSinceTap();
      char nm7[8]; strncpy(nm7, en.name, 7); nm7[7] = 0;
      if (e < 1.8f) { snprintf(buf, sizeof(buf), "%s APPEARS!", nm7); txt(buf, 314, 154, 2, 0xFFFF, 2); }
      else if (left < 30) { snprintf(buf, sizeof(buf), "LEAVING... %d", left < 0 ? 0 : left); txt(buf, 314, 154, 2, hex(0xff9a8a), 2); }
      else if (((int)(t * 1.6f)) % 2 == 0) txt("TAP = THROW", 314, 154, 2, hex(0xbfeee8), 2);
    }
  }
  if (phase == CAUGHT && e > .4f) {
    txt("CAUGHT!", 160, 58, 4, hex(0xffcf4a), 1);
    if (isNew) txt("NEW IN THE DEX", 160, 96, 2, 0xFFFF, 1);
    if (en.shiny) txt("* SHINY *", 160, 116, 2, hex(0xffcf4a), 1);
    if (e > 1.4f) txt(macOnRight ? "TO THE MAC  >>" : "<<  TO THE MAC", 160, 140, 2, hex(0xbfeee8), 1);
  }
  if (phase == FLEE && e > .3f) {
    blendRect(0, 40, dc::W, 84, hex(0x0a0c16), 153);
    txt(en.name, 160, 48, 2, 0xFFFF, 1);
    txt(timeoutFlee ? "WANDERED OFF..." : "RAN AWAY...", 160, 66, 2, 0xFFFF, 1);
    txt("MISSED", 160, 88, 4, hex(0xff7a6a), 1);
  }
}

static uint32_t lastLinkMs = 0;
static void render() {
  float t = millis() / 1000.0f;
  drawBackground();
  drawClouds(t);
  drawSmoke(t);
  drawCreature(t);
  drawTufts(t);
  drawWeather(t);
  if (sv.enc.active && phase != IDLE && phase != ALERT) drawParticles(t);
  drawBall(t);
  drawAlert();
  drawHUD(t);
  if (!lastLinkMs || millis() - lastLinkMs > 15000) txt("MAC ?", 312, 8, 1, hex(0xff9a8a), 2);
}

static void drawNight() {
  blendRect(0, 0, dc::W, dc::H, hex(0x05060f), 200);
  txt("GOOD NIGHT", 160, 44, 4, hex(0xbfc8ff), 1);
  txt("THE CREATURES WILL WAIT", 160, 92, 2, 0xFFFF, 1);
  txt("TAP TO WAKE", 160, 120, 2, hex(0x8a93b8), 1);
}

// ------------------------------------------------------------- USB link with the Mac
// Mac -> board (one command per line):
//   ?                                   -> "H hunt 1" then "N <id> <shiny> <biome>"
//   T <epoch>                           time
//   W <weather 0..5>                    sun clouds rain storm snow fog
//   I <caught> <total>                  dex counter
//   O <L|R>                             side of the Mac relative to the board
//   B <biome> <grass 565> <tip 565>     then 86 lines "b <y> <160 565 colors in hex>"
//   S <slot> <id> <frames> <w> <h> <durations,..>   then "L <slot> <565 colors in hex>"
//                                       and lines "p <slot> <frame> <y> <indices in hex>"
//   E <id> <rarity 0..4> <shiny> <biome> <name>     new encounter
//   Y <new 0|1>                         reply to a catch
//   a <seq>                             event acknowledged
//   Z                                   -> "k" (the Mac waits before sending more)
//   X throw | X restart | X sleep | X wake   tests (sleep/wake = night mode)
//   Q                                   -> "J {json}" debug state
// Board -> Mac: "V/C/M <seq> <id> <shiny> <x>" (seen, caught [x = throw number], missed [x = 1 if 5 min timeout])
//               "N <id> <shiny> <biome>": what to display (0 = no encounter)
//               "D <1|0>": the board goes to sleep (swipe) / wakes up
static inline int hexv(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
static const char* nextTok(const char*& p) {
  while (*p == ' ') p++;
  const char* s = p;
  while (*p && *p != ' ') p++;
  return s;
}
static long tokInt(const char*& p) { const char* s = nextTok(p); return strtol(s, nullptr, 10); }

static void sendStatus() {
  if (sv.enc.active && phase != IDLE) Serial.printf("N %u %u %u\n", sv.enc.id, sv.enc.shiny, sv.enc.biome);
  else Serial.println("N 0 0 0");
  Serial.printf("D %d\n", night ? 1 : 0);
}

static void handleLine(char* line) {
  char k = line[0];
  if (!k) return;
  lastLinkMs = millis() ? millis() : 1;
  const char* p = line + 1;
  switch (k) {
    case '?':
      Serial.printf("H hunt %d\n", PROTO_VERSION);
      sendStatus();
      resendEvents();
      break;
    case 'T': {
      long long ep = atoll(p);
      if (ep > 1700000000LL) { struct timeval tv = {(time_t)ep, 0}; settimeofday(&tv, nullptr); }
      break;
    }
    case 'W': weather = constrain((int)tokInt(p), 0, 5); break;
    case 'I': dexCaught = tokInt(p); dexTotal = tokInt(p); break;
    case 'O': while (*p == ' ') p++; macOnRight = *p != 'L'; break;
    case 'B': {
      bgBiome = constrain((int)tokInt(p), 0, NUM_BIOMES - 1);
      tuftBase = (uint16_t)strtol(nextTok(p), nullptr, 16);
      tuftTip = (uint16_t)strtol(nextTok(p), nullptr, 16);
      bgRows = 0;
      break;
    }
    case 'b': {
      int y = tokInt(p);
      while (*p == ' ') p++;
      if (y < 0 || y >= 86 || strlen(p) < 640) break;
      uint16_t* d = bg + y * 160;
      for (int x = 0; x < 160; x++, p += 4) d[x] = (hexv(p[0]) << 12) | (hexv(p[1]) << 8) | (hexv(p[2]) << 4) | hexv(p[3]);
      if (++bgRows >= 86) bgValid = true;
      break;
    }
    case 'S': {
      int si = tokInt(p);
      if (si < 0 || si > 1) break;
      Slot& s = slots[si];
      s.ready = false;
      s.forId = tokInt(p);
      int n = tokInt(p), w = tokInt(p), h = tokInt(p);
      if (n < 1 || n > 8 || w < 1 || h < 1 || (uint32_t)n * w * h > s.cap) { Serial.println("[img] too large"); s.n = 0; break; }
      s.n = n; s.w = w; s.h = h; s.totalMs = 0;
      const char* d = nextTok(p);
      for (int i = 0; i < n; i++) { s.durs[i] = (uint16_t)strtol(d, (char**)&d, 10); if (*d == ',') d++; if (!s.durs[i]) s.durs[i] = 100; s.totalMs += s.durs[i]; }
      memset(s.data, 0, (uint32_t)n * w * h);
      s.rowsLeft = n * h;
      break;
    }
    case 'L': {
      int si = tokInt(p);
      if (si < 0 || si > 1) break;
      while (*p == ' ') p++;
      Slot& s = slots[si];
      s.pal[0] = 0;
      for (int i = 1; i < 256 && p[0] && p[1] && p[2] && p[3]; i++, p += 4) s.pal[i] = (hexv(p[0]) << 12) | (hexv(p[1]) << 8) | (hexv(p[2]) << 4) | hexv(p[3]);
      break;
    }
    case 'p': {
      int si = tokInt(p), f = tokInt(p), y = tokInt(p);
      if (si < 0 || si > 1) break;
      Slot& s = slots[si];
      if (!s.n || f < 0 || f >= s.n || y < 0 || y >= s.h) break;
      while (*p == ' ') p++;
      if ((int)strlen(p) < s.w * 2) break;
      uint8_t* d = s.data + ((uint32_t)f * s.h + y) * s.w;
      for (int x = 0; x < s.w; x++, p += 2) d[x] = (hexv(p[0]) << 4) | hexv(p[1]);
      if (--s.rowsLeft <= 0) s.ready = true;
      break;
    }
    case 'E': {
      int id = tokInt(p), rar = tokInt(p), sh = tokInt(p), bi = tokInt(p);
      while (*p == ' ') p++;
      if (night) { Serial.println("D 1"); break; }  // the board is asleep: no encounter
      if (sv.enc.active && phase != IDLE) break;  // an encounter is already running
      startEncounter(id, rar, sh, bi, p);
      break;
    }
    case 'Y': isNew = tokInt(p) == 1; break;
    case 'a': {
      uint32_t seq = tokInt(p);
      for (int i = 0; i < 8; i++) if (sv.out[i].used && sv.out[i].seq == seq) { sv.out[i].used = 0; saveNow(); }
      break;
    }
    case 'Z': Serial.println("k"); break;
    case 'X': {  // tests from the Mac: "X throw" = tap the screen, "X restart" = like unplug/replug
      while (*p == ' ') p++;
      if (!strcmp(p, "throw")) tap();
      else if (!strcmp(p, "restart")) { saveNow(); delay(50); ESP.restart(); }
      else if (!strcmp(p, "sleep")) { if (canSleep()) setNight(true); else Serial.println("D 0"); }
      else if (!strcmp(p, "wake")) setNight(false);
      break;
    }
    case 'Q':
      Serial.printf("J {\"app\":\"hunt\",\"phase\":%d,\"enc\":%u,\"balls\":%u,\"bg\":%d,\"img\":%d,\"time\":%d,\"night\":%d}\n", phase, sv.enc.active ? sv.enc.id : 0, sv.enc.balls, bgValid, slots[0].ready, timeValid(), night);
      break;
    default: break;
  }
}

static void serialPoll() {
  static char line[1200];
  static int len = 0;
  int budget = 24000;  // don't block the display for too long
  while (Serial.available() && budget-- > 0) {
    char ch = Serial.read();
    if (ch == '\r') continue;
    if (ch == '\n') { line[len] = 0; handleLine(line); len = 0; continue; }
    if (len < (int)sizeof(line) - 1) line[len++] = ch;
  }
  static uint32_t lastResend = 0;
  if (lastLinkMs && millis() - lastResend > 5000) { lastResend = millis(); resendEvents(); }
}

// ------------------------------------------------------------- BOOT button: short press = throw (or wake), 2 s = restart
static void bootButtonPoll() {
  static uint32_t pressedAt = 0;
  bool down = digitalRead(PIN_BOOT_BTN) == LOW;
  if (down && !pressedAt) pressedAt = millis();
  if (down && pressedAt && pressedAt != 0xFFFFFFFF && millis() - pressedAt > 2000) {
    pressedAt = 0xFFFFFFFF;
    saveNow();
    gfx->fillScreen(0);
    delay(100);
    ESP.restart();
  }
  if (!down) {
    if (pressedAt && pressedAt != 0xFFFFFFFF && millis() - pressedAt < 600) tap();
    pressedAt = 0;
  }
}

// ------------------------------------------------------------- setup / loop
void setup() {
  Serial.setRxBufferSize(8192);
  Serial.begin(115200);
  delay(150);
  ledcAttach(PIN_LCD_BL, 5000, 8);
  ledcWrite(PIN_LCD_BL, 0);
  gfx->begin();
  lcdInit();
  gfx->fillScreen(0);
  touchInit();
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  setenv("TZ", TZ_PARIS, 1);
  tzset();
  bootMs = millis();

  prefs.begin("deskdex", false);  // dedicated NVS namespace, other programs leave it alone
  if (prefs.getBytesLength("s") != sizeof(sv) || prefs.getBytes("s", &sv, sizeof(sv)) != sizeof(sv) || sv.magic != SAVE_MAGIC) {
    memset(&sv, 0, sizeof(sv));
    sv.magic = SAVE_MAGIC;
    sv.nextSeq = 1;
  }
  if (sv.enc.active) {  // plugged back in mid-encounter: resume it
    bgBiome = sv.enc.biome;
    phase = READY;
    t0 = millis() - 2000;
    lastTapMs = millis();
    resumePending = true;
  }
  // boot screen
  cv.clear(0);
  txt("DESKDEX", 160, 58, 4, hex(0x6fd3c7), 1);
  txt(sv.enc.active ? "RESUMING ENCOUNTER..." : "WAITING FOR MAC...", 160, 104, 2, hex(0x9aa0b0), 1);
  pushFrame();
  for (int i = 0; i <= BL_ON; i += 20) { ledcWrite(PIN_LCD_BL, i); delay(15); }
  if (prefs.getUChar("night", 0)) { night = true; nightAt = millis() - NIGHT_FADE_MS; }  // it was asleep: back to sleep
  Serial.printf("H hunt %d\n", PROTO_VERSION);
  sendStatus();
}

void loop() {
  static uint32_t lastFrame = 0;
  serialPoll();
  int g = touchGesture();
  if (night) { if (g != TOUCH_NONE) setNight(false); }
  else if (g == TOUCH_SWIPE_RIGHT) { if (canSleep()) setNight(true); }
  else if (g == TOUCH_TAP) tap();
  bootButtonPoll();
  updatePhase();
  if (night) {  // "good night" fade, then a black screen with the backlight off
    uint32_t e = millis() - nightAt;
    if (e < NIGHT_FADE_MS) {
      if (millis() - lastFrame >= 40) {
        lastFrame = millis();
        render(); drawNight(); pushFrame();
        ledcWrite(PIN_LCD_BL, (int)(BL_ON * (1.0f - (float)e / NIGHT_FADE_MS)));
      }
    } else if (!nightDark) {
      nightDark = true;
      ledcWrite(PIN_LCD_BL, 0);
      cv.clear(0); pushFrame();
    }
    delay(5);
    return;
  }
  if (millis() - lastFrame >= 40) {
    lastFrame = millis();
    render();
    pushFrame();
  }
  delay(1);
}
