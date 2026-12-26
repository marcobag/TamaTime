#ifndef BEEPLET_WORLD_MOTION_H
#define BEEPLET_WORLD_MOTION_H
// Piggyback on completed LCD poses. Do not spend a wakeup on scenery.
// Slow holds advance the same clock as fast ones, at most four steps/s.
typedef struct {
  uint16_t hold_ms, remainder_ms;
  uint8_t phase;
} WorldMotion;

static void world_advance(WorldMotion *motion, bool visible, bool resting,
                          int charge, bool external) {
  if (!visible || resting || (!external && charge<=20)) return;
  unsigned elapsed=motion->hold_ms+motion->remainder_ms;
  motion->phase=(uint8_t)(motion->phase+elapsed/250);
  motion->remainder_ms=elapsed%250;
}
#endif
