#include "motion.h"

#include <string.h>

enum { STILL = 4, LCD_BYTES = 64, HEADER = 70, MAX_STEPS = 160 };

// Steps can begin at odd byte offsets. Never cast the input to uint16_t *.
static uint16_t step_at(const Motion *m, unsigned index) {
  const uint8_t *p = m->data + m->steps + 2 * index;
  return p[0] | ((uint16_t)p[1] << 8);
}

// Called only for validated steps. Sprites are tightly packed LSB first,
// while the full LCD uses four MSB-first bytes per row.
static void paint(const Motion *m, uint16_t step, uint8_t lcd[LCD_BYTES]) {
  const uint8_t *s = m->data + m->sprites[(step >> 9) & 7];
  unsigned origin = step & 511;
  unsigned bit = 0;
  memset(lcd, 0, LCD_BYTES);
  for (unsigned row = 0; row < s[1]; ++row, origin += 32) {
    for (unsigned x = 0; x < s[0]; ++x, ++bit) {
      if (s[2 + (bit >> 3)] & (1u << (bit & 7))) {
        unsigned pixel = origin + x;
        lcd[pixel >> 3] |= 0x80u >> (pixel & 7);
      }
    }
  }
}

static bool closes_on_still(const Motion *m, unsigned last) {
  uint8_t lcd[LCD_BYTES];
  paint(m, step_at(m, 0), lcd);
  if (memcmp(lcd, m->data + STILL, LCD_BYTES) != 0) return false;
  paint(m, step_at(m, last), lcd);
  return memcmp(lcd, m->data + STILL, LCD_BYTES) == 0;
}

bool motion_parse(Motion *dest, const uint8_t *bytes, size_t len) {
  if (!dest || !bytes || len < HEADER || len > MOTION_MAX_BYTES ||
      bytes[0] != 1 || (bytes[1] & ~(MOTION_ATTENTION | MOTION_STALE | MOTION_PAUSED)) ||
      bytes[2] > 2 || (bytes[3] > 11 && bytes[3] != 255)) {
    return false;
  }

  // AppMessage owns the source only until its receive callback returns.
  if (bytes != dest->data) memcpy(dest->data, bytes, len);
  const uint8_t *p = dest->data;
  dest->flags = p[1];
  dest->profile = p[2];
  dest->stage = p[3];
  dest->count = 0;

  // Every optional validation failure leaves the confirmed LCD available.
  unsigned shapes = p[68], steps = p[69];
  if ((dest->flags & (MOTION_STALE | MOTION_PAUSED)) || !dest->profile ||
      !dest->stage || dest->stage == 255 || !shapes || shapes > 8 ||
      steps < 3 || steps > MAX_STEPS) return true;

  size_t offset = HEADER;
  for (unsigned i = 0; i < shapes; ++i) {
    if (offset + 2 > len) return true;
    unsigned w = p[offset], h = p[offset + 1];
    if (!w || !h || w > 32 || h > 16) return true;
    dest->sprites[i] = (uint16_t)offset;
    offset += 2 + (w * h + 7) / 8;
  }
  if (offset + 2 * steps != len) return true;
  dest->steps = (uint16_t)offset;

  for (unsigned i = 0; i < steps; ++i) {
    uint16_t step = step_at(dest, i);
    unsigned sprite = (step >> 9) & 7;
    if (sprite >= shapes) return true;
    const uint8_t *s = p + dest->sprites[sprite];
    if ((step & 31) + s[0] > 32 || ((step >> 5) & 15) + s[1] > 16) return true;
  }
  // The repeated last pose proves continuity, but has no playback delay.
  if (closes_on_still(dest, steps - 1)) dest->count = (uint8_t)(steps - 1);
  return true;
}

uint16_t motion_frame(const Motion *motion, uint8_t index, bool screen[16][32]) {
  if (!motion || !screen) return 0;
  uint8_t rendered[LCD_BYTES];
  const uint8_t *lcd = motion->data + STILL;
  uint16_t hold = 0;
  if (index < motion->count) {
    uint16_t step = step_at(motion, index);
    paint(motion, step, rendered);
    lcd = rendered;
    hold = ((step >> 12) + 1) * 50;
  }
  for (unsigned y = 0; y < 16; ++y) {
    for (unsigned x = 0; x < 32; ++x) {
      screen[y][x] = (lcd[4 * y + (x >> 3)] & (0x80u >> (x & 7))) != 0;
    }
  }
  return hold;
}

int motion_match(const Motion *motion, const bool screen[16][32]) {
  if (!motion || !motion->count || !screen) return -1;
  uint8_t target[LCD_BYTES] = {0}, rendered[LCD_BYTES];
  for (unsigned y = 0; y < 16; ++y) {
    for (unsigned x = 0; x < 32; ++x) {
      if (screen[y][x]) target[4 * y + (x >> 3)] |= 0x80u >> (x & 7);
    }
  }
  for (unsigned i = 0; i < motion->count; ++i) {
    paint(motion, step_at(motion, i), rendered);
    if (memcmp(rendered, target, LCD_BYTES) == 0) return (int)i;
  }
  return -1;
}
