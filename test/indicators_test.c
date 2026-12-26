#include "../TamaTime/src/c/indicators.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
  uint8_t detail[13] = {1, 4, 3, 2, 14, 0, 0, 255, 255, 255, 255, 255, 255};
  const uint8_t expected[] = {0, 0x08, 0x02, 0x01, 0x04, 0x40, 0x10, 0x80};
  for (unsigned need = 0; need < 256; ++need) {
    detail[6] = need;
    for (unsigned flags = 0; flags < 256; ++flags) {
      detail[5] = flags;
      for (unsigned state = 0; state < 16; ++state) {
        bool attention = state & 1, stale = state & 2, paused = state & 4, stats = state & 8;
        uint8_t mask = 0;
        if (need < 8 && !stale && !paused && !(flags & (8 | 32 | 64 | 128))) {
          mask = expected[need] | (attention ? 0x80 : 0) | (stats ? 0x20 : 0);
        }
        assert(beeplet_indicators(detail, attention, stale, paused, stats) == mask);
      }
    }
  }

  // Empty hearts and sleep alone do not request food, play or lights.
  detail[1] = detail[2] = detail[6] = 0;
  detail[5] = 1;
  assert(beeplet_indicators(detail, false, false, false, false) == 0);
  detail[6] = 3;
  detail[1] = 5;
  assert(beeplet_indicators(detail, true, false, false, true) == 0);
  detail[1] = 4;
  detail[2] = 255;
  assert(beeplet_indicators(detail, true, false, false, true) == 0);
  detail[2] = 0;
  for (unsigned version = 2; version < 256; ++version) {
    detail[0] = version;
    assert(beeplet_indicators(detail, true, false, false, true) == 0);
  }
  detail[0] = 0;
  assert(beeplet_indicators(detail, true, false, false, true) == 0x80);
  assert(beeplet_indicators(NULL, true, false, false, true) == 0x80);
  assert(beeplet_indicators(NULL, false, false, false, true) == 0);
  assert(beeplet_indicators(NULL, true, true, false, false) == 0);
  assert(beeplet_indicators(detail, true, false, true, false) == 0);
  puts("LCD indicators OK");
  return 0;
}
