// Run from the repository root:
// cc -std=c99 -Wall -Wextra -Werror test/motion_test.c TamaTime/src/c/motion.c -o /tmp/motion_test
#include "../TamaTime/src/c/motion.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { START = 77, SIZE = START + 6 };

static void put(uint8_t *p, unsigned x, unsigned y, unsigned sprite, unsigned ticks) {
  unsigned step = x | y << 5 | sprite << 9 | (ticks - 1) << 12;
  p[0] = (uint8_t)step;
  p[1] = (uint8_t)(step >> 8);
}

static void fixture(uint8_t packet[MOTION_MAX_BYTES]) {
  memset(packet, 0, MOTION_MAX_BYTES);
  packet[0] = 1;
  packet[1] = MOTION_ATTENTION;
  packet[2] = 2;
  packet[3] = 11;
  // A diagonal 3x3 matrix at x=7 crosses both byte and row boundaries.
  packet[4 + 0] = 1;
  packet[4 + 5] = 128;
  packet[4 + 9] = 64;
  packet[68] = 2;
  packet[69] = 3;
  packet[70] = 3;
  packet[71] = 3;
  packet[72] = 17;
  packet[73] = 1;
  packet[74] = 1;
  packet[75] = 1;
  packet[76] = 1;
  put(packet + START, 7, 0, 0, 1);
  put(packet + START + 2, 31, 15, 1, 16);
  put(packet + START + 4, 7, 0, 0, 3);
}

static void check_still(const bool screen[16][32]) {
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 32; ++x) {
      assert(screen[y][x] == (y < 3 && x == y + 7));
    }
  }
}

static void round_trip(void) {
  uint8_t bytes[MOTION_MAX_BYTES];
  bool screen[16][32] = {{0}};
  Motion m = {0};
  fixture(bytes);
  assert(motion_parse(&m, bytes, SIZE));
  assert(m.count == 2 && m.flags == MOTION_ATTENTION && m.profile == 2 && m.stage == 11);
  assert(motion_match(&m, screen) == -1);
  memset(bytes, 0, sizeof(bytes));
  Motion copy = m;
  memset(&m, 0, sizeof(m));
  assert(motion_frame(&copy, 0, screen) == 50);
  check_still(screen);
  assert(motion_match(&copy, screen) == 0);
  assert(motion_frame(&copy, 1, screen) == 800);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 32; ++x) {
      assert(screen[y][x] == (y == 15 && x == 31));
    }
  }
  assert(motion_match(&copy, screen) == 1);
  screen[0][0] = true;
  assert(motion_match(&copy, screen) == -1);
  assert(motion_frame(&copy, 2, screen) == 0);
  check_still(screen);
  assert(motion_frame(&copy, 255, screen) == 0);
  check_still(screen);
}

static void bad_headers(void) {
  Motion m = {0};
  uint8_t packet[MOTION_MAX_BYTES];
  fixture(packet);
  assert(motion_parse(&m, packet, SIZE));
  assert(!motion_parse(NULL, packet, SIZE));
  assert(!motion_parse(&m, NULL, SIZE));
  assert(!motion_parse(&m, packet, MOTION_MAX_BYTES + 1));
  for (int n = 0; n < 70; ++n) assert(!motion_parse(&m, packet, n));
  const uint8_t bad[] = {2, 8, 3, 12};
  for (int i = 0; i < 4; ++i) {
    fixture(packet);
    packet[i] = bad[i];
    assert(!motion_parse(&m, packet, SIZE));
  }
  // A header failure must leave the previous sequence intact.
  bool screen[16][32];
  assert(m.count == 2 && motion_frame(&m, 0, screen) == 50);
  check_still(screen);
}

static void static_only(Motion *m, uint8_t *bytes, size_t size) {
  bool screen[16][32];
  assert(motion_parse(m, bytes, size));
  assert(m->count == 0);
  assert(motion_frame(m, 0, screen) == 0);
  check_still(screen);
  assert(motion_match(m, screen) == -1);
}

static void fallback(void) {
  Motion m = {0};
  uint8_t packet[MOTION_MAX_BYTES];
  fixture(packet);
  assert(motion_parse(&m, packet, SIZE));
  for (size_t n = 70; n < SIZE; ++n) static_only(&m, packet, n);
  static_only(&m, packet, SIZE + 1);
  packet[68] = packet[69] = 0;
  static_only(&m, packet, 70);
  const uint8_t bad[][2] = {
    {1, MOTION_STALE}, {1, MOTION_PAUSED}, {2, 0}, {3, 0}, {3, 255},
    {68, 0}, {68, 9}, {69, 2}, {69, 161}, {70, 0}, {70, 33}, {71, 0},
    {71, 17}, {72, 0}, {START, 8}, {START + 4, 8}
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    fixture(packet);
    packet[bad[i][0]] = bad[i][1];
    static_only(&m, packet, SIZE);
  }
  fixture(packet);
  put(packet + START + 2, 30, 0, 0, 1);
  static_only(&m, packet, SIZE);
  put(packet + START + 2, 0, 14, 0, 1);
  static_only(&m, packet, SIZE);
  put(packet + START + 2, 0, 0, 2, 1);
  static_only(&m, packet, SIZE);
}

static void limits(void) {
  uint8_t packet[MOTION_MAX_BYTES] = {1, 0, 1, 2};
  Motion m = {0};
  bool screen[16][32];
  // Fill the packet exactly. Seven tiny shapes, one 16x16, 160 steps,
  // then pad the seventh sprite from one data byte to four.
  packet[4] = 128;
  packet[68] = 8;
  packet[69] = 160;
  size_t offset = 70;
  for (int i = 0; i < 8; ++i) {
    unsigned side = i == 7 ? 16 : i == 6 ? 5 : 1;
    packet[offset++] = side;
    packet[offset++] = side;
    packet[offset] = 1;
    offset += (side * side + 7) / 8;
  }
  for (int i = 0; i < 160; ++i) {
    if (i == 158) put(packet + offset, 16, 0, 7, 10);
    else put(packet + offset, 0, 0, 0, 9);
    offset += 2;
  }
  assert(offset == sizeof(packet));
  assert(motion_parse(&m, packet, offset) && m.count == 159);
  assert(motion_frame(&m, 158, screen) == 500 && screen[0][16]);
  assert(motion_match(&m, screen) == 158);
  assert(motion_frame(&m, 159, screen) == 0 && screen[0][0]);
}

int main(void) {
  round_trip();
  bad_headers();
  fallback();
  limits();
  printf("Motion decoder OK, %zu bytes of state\n", sizeof(Motion));
  return 0;
}
