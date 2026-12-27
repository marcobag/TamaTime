// cc -std=c99 -Wall -Wextra -Werror -pedantic test/agenda_motion_test.c -o /tmp/beeplet-title
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../TamaTime/src/c/agenda_motion.h"

// Follow the actual timer deadlines rather than assuming a steady frame rate.
// The first and last holds must not generate intermediate wake-ups.
static unsigned pass(int pixels, bool detail, unsigned start, unsigned cadence) {
  const unsigned finish = start + title_duration(pixels, detail);
  TitleFrame frame = title_frame(pixels, 0, detail, start, cadence);
  assert(frame.offset == 0 && frame.wait == start);
  frame = title_frame(pixels, start - 1, detail, start, cadence);
  assert(frame.offset == 0 && frame.wait == 1);
  unsigned changes = 0;
  for (unsigned t = start; t < finish; ) {
    frame = title_frame(pixels, t, detail, start, cadence);
    assert(frame.offset >= 0 && frame.offset < pixels);
    assert(frame.wait && frame.wait <= finish - t);
    assert(frame.wait >= cadence || t + frame.wait == finish);
    t += frame.wait;
    TitleFrame next = title_frame(pixels, t, detail, start, cadence);
    assert(next.offset > frame.offset && next.offset <= pixels);
    ++changes;
  }
  assert(changes > 0 && changes <= (unsigned)pixels);
  frame = title_frame(pixels, finish, detail, start, cadence);
  assert(frame.offset == pixels);
  if (detail) {
    assert(frame.wait == 0);
    frame = title_frame(pixels, UINT32_MAX, detail, start, cadence);
    assert(frame.offset == pixels && frame.wait == 0);
  } else {
    assert(frame.wait == 1600);
    const unsigned cycle = finish + frame.wait;
    for (unsigned n = 1; n <= 3; n++) {
      frame = title_frame(pixels, n * cycle - 1, false, start, cadence);
      assert(frame.offset == pixels && frame.wait == 1);
      frame = title_frame(pixels, n * cycle, false, start, cadence);
      assert(frame.offset == 0 && frame.wait == start);
    }
  }
  return changes;
}

static void pair(int first, int second, unsigned cadence) {
  const unsigned a = title_start(0), b = title_start(first);
  const unsigned close = detail_duration(first, second);
  assert(a == 900);
  assert(b == (first > 0 ? a + title_duration(first, true) + 900 : a));
  assert(close >= 5000 && close <= 12750);
  assert(close >= a + title_duration(first, true) + 950);
  if (second > 0) assert(close >= b + title_duration(second, true) + 950);
  // Sample all millisecond boundaries, including late callbacks. Only one
  // title may move. Restore the first before starting a long second.
  for (unsigned t = 0; t <= close; t++) {
    TitleFrame x = title_frame(first, t, true, a, cadence);
    TitleFrame y = title_frame(second, t, true, b, cadence);
    AgendaFrame f=reading_frame(first,second,t,cadence);
    assert(f.first==((second>0 && t>=b) ? 0 : x.offset));
    assert(f.second==y.offset);
    assert(!f.first || !f.second);
    if (t>=close-950) assert(!f.wait);
    if (t < b) assert(y.offset == 0);
    if (t >= b && first > 0) assert(x.offset == first && !x.wait);
    if (t >= close - 950) {
      assert(x.offset == (first > 0 ? first : 0) && !x.wait);
      assert(y.offset == (second > 0 ? second : 0) && !y.wait);
    }
  }
}

int main(void) {
  for (int detail = 0; detail <= 1; detail++) {
    for (int px = -80; px <= 0; px++) {
      assert(title_duration(px, detail) == 0);
      TitleFrame stationary = title_frame(px, 1234, detail, 700, 135);
      assert(stationary.offset == 0 && stationary.wait == 0);
    }
    for (int px = 1; px <= 1024; px++) {
      unsigned start = detail ? title_start(0) : 1800;
      unsigned normal = pass(px, detail, start, detail ? 135 : 300);
      unsigned saving = pass(px, detail, start, detail ? 450 : 1000);
      assert(saving <= normal);
      if (px >= 40) assert(saving < normal);
    }
  }
  assert(detail_duration(0, 0) == 5000);
  assert(detail_duration(1024, 1024) == 12750);
  pair(0, 0, 135);
  pair(0, 210, 135);
  pair(340, 0, 450);
  pair(12, 340, 135);
  pair(500, 247, 450);
  pair(1024, 1024, 450);
  puts("Title motion: rests, repeat, fitting labels, sequential rows and power-saving cadence OK");
  return 0;
}
