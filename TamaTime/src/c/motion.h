#ifndef TAMATIME_MOTION_H
#define TAMATIME_MOTION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MOTION_ATTENTION 1
#define MOTION_STALE 2
#define MOTION_PAUSED 4
#define MOTION_MAX_BYTES 448

// Offsets are relative to the owned packet, so copying a Motion is safe.
typedef struct {
  uint8_t flags, profile, stage, count; // playable steps, excluding the closing pose
  uint16_t sprites[8], steps;
  uint8_t data[MOTION_MAX_BYTES];
} Motion;

// A bad header leaves dest untouched. A bad optional sequence keeps the still.
bool motion_parse(Motion *dest, const uint8_t *bytes, size_t len);

// Returns the hold time in ms, or 0 for the still (also used for invalid indices).
uint16_t motion_frame(const Motion *motion, uint8_t index, bool screen[16][32]);

// Find a seamless entry point in a new sequence, or -1 if there isn't one.
int motion_match(const Motion *motion, const bool screen[16][32]);

#endif
