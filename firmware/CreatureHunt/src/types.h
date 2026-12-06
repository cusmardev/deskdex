// Creature Hunt types (in a header for the Arduino tool, which generates prototypes before the code).
#pragma once
#include <stdint.h>

// Images sent by the Mac: 0 = creature, 1 = orb
struct Slot {
  uint8_t* data;
  uint32_t cap;
  uint16_t w = 0, h = 0, n = 0, durs[8] = {0}, pal[256] = {0};
  uint32_t totalMs = 0;
  int rowsLeft = 0;
  bool ready = false;
  uint16_t forId = 0;
};

enum Phase { IDLE, ALERT, REVEAL, READY, THROW, ABSORB, DROP, SHAKE, CAUGHT, BREAK, FLEE };

struct Enc {  // what gets saved
  uint8_t active, rar, shiny, biome, balls, revealed, pad[2];
  uint16_t id, pad2;
  uint32_t lastTapEpoch;
  char name[24];
};
struct Ev { uint32_t seq; char kind; uint8_t shiny, extra, used; uint16_t id, pad; };
struct Save { uint32_t magic; Enc enc; Ev out[8]; uint32_t nextSeq; };
