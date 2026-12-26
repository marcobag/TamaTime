#ifndef BEEPLET_INDICATORS_H
#define BEEPLET_INDICATORS_H

#include <stdbool.h>
#include <stdint.h>

// Bits 0–3 are the top LCD row, bits 4–7 the bottom row, left to right.
static inline uint8_t beeplet_indicators(const uint8_t detail[13], bool attention,
                                         bool stale, bool paused, bool showing_stats) {
  enum {
    meal = 1, light = 2, play = 4, medicine = 8,
    clean = 16, scale = 32, discipline = 64, faces = 128
  };
  // The server's v1 need codes are independent of the physical LCD order.
  static const uint8_t needs[] = {0, medicine, light, meal, play, discipline, clean, faces};
  if (stale || paused) return 0;
  uint8_t mask = attention ? faces : 0;
  if (!detail || !detail[0]) return mask;  // Legacy motion packets.
  // Suppress paused, dead, egg, stale or unknown life states.
  if (detail[0] != 1 || (detail[5] & 0xE8) || detail[1] > 4 || detail[2] > 4 ||
      detail[6] >= sizeof(needs)) return 0;
  return mask | needs[detail[6]] | (showing_stats ? scale : 0);
}

#endif
