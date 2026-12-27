// cc -std=gnu99 -Wall -Wextra -Werror -Itest/stub test/freeze_test.c TamaTime/src/c/motion.c -o /tmp/beeplet-freeze
// The real inbox, motion decoder, timers and LCD, with a synthetic 2x2 sprite.
#include <stdio.h>
#include <pebble.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main watchface_main
#include "../TamaTime/src/c/tamagotchi_face.c"
#undef main
#pragma GCC diagnostic pop

enum { BLANK, MENU, BEFORE, AFTER, SITTER = 4 };

static void connect_face(bool connected, uint8_t mode) {
  DictionaryIterator it = {0};
  it.field[MESSAGE_KEY_Configured].length = 1;
  it.field[MESSAGE_KEY_Configured].value->uint8 = connected;
  it.field[MESSAGE_KEY_MotionMode].length = 1;
  it.field[MESSAGE_KEY_MotionMode].value->uint8 = mode;
  prv_inbox_received_handler(&it, NULL);
}

static void timed_packet(int kind, int flags, int status, int profile, int stage, uint8_t minutes) {
  DictionaryIterator it = {0};
  Tuple *image = &it.field[MESSAGE_KEY_MotionData];
  image->type = TUPLE_BYTE_ARRAY;
  image->length = 70;
  uint8_t *b = image->value->data;
  b[0] = 1;
  b[1] = flags;
  b[2] = profile;
  b[3] = stage;
  if (kind == BEFORE || kind == AFTER) {
    // Two distinct walks, six half-second steps and an exact closing pose.
    unsigned x = kind == BEFORE ? 0 : 16;
    b[4 + x/8] = b[8 + x/8] = 0xc0;
    b[68] = 1;
    b[69] = 7;
    b[70] = b[71] = 2;
    b[72] = 0x0f;
    for (unsigned i = 0; i < 7; ++i) {
      b[73 + 2*i] = x + i%6;
      b[74 + 2*i] = 0x90;
    }
    image->length = 87;
  } else if (kind == MENU) {
    b[67] = 0xff; // A transient frame that is nonempty but has no walk.
  }
  Tuple *ctx = &it.field[MESSAGE_KEY_ContextData];
  ctx->type = TUPLE_BYTE_ARRAY;
  ctx->length = 13;
  const uint8_t detail[] = {1, kind == BEFORE ? 2 : 3, 4, 3, 20, status,
                            flags & MOTION_ATTENTION ? 5 : 0, 255, 255, 255, 255, minutes, 0};
  memcpy(ctx->value->data, detail, sizeof(detail));
  prv_inbox_received_handler(&it, NULL);
}

static void packet(int kind, int flags, int status, int profile, int stage) {
  timed_packet(kind, flags, status, profile, stage, 60);
}

static void begin_walk(uint8_t mode) {
  connect_face(false, mode);
  connect_face(true, mode);
  packet(BEFORE, MOTION_ATTENTION, SITTER, 1, 2);
  assert(sitter_active() && s_showingAttentionIcon && s_detail[6] == 5);
  assert(pet_lcd()[0][0] && s_motion.count == 6);
}

static void interruption(int kind) {
  begin_walk(ALWAYS);
  int requests = sends, vibrations = buzzes;
  elapse(60000);
  tick_handler(NULL, MINUTE_UNIT);
  assert(sends == requests + 1);
  packet(kind, 0, SITTER, 1, 2);
  assert(pet_lcd()[0][0] && s_step_timer);
  assert(!s_showingAttentionIcon && sitter_active() && !s_detail[6] && s_detail[1] == 3);
  elapse(500);
  assert(!pet_lcd()[0][0] && pet_lcd()[0][1]);
  elapse(59500);
  tick_handler(NULL, MINUTE_UNIT);
  assert(sends == requests + 2 && sent_draws == 120);
  packet(AFTER, 0, SITTER, 1, 2);
  assert(s_step_timer && pet_lcd()[0][16] && !pet_lcd()[0][0]);
  elapse(500);
  assert(pet_lcd()[0][17] && !pet_lcd()[0][16]);
  assert(sends == requests + 2 && buzzes == vibrations);
}

static void limit(void) {
  // Align this test to a whole second for the wall clock in the stub.
  elapse((1000 - now_ms%1000)%1000);
  begin_walk(ALWAYS);
  int requests = sends;
  elapse(60000);
  packet(BLANK, 0, SITTER, 1, 2);
  elapse(60000);
  packet(BLANK, 0, SITTER, 1, 2);
  assert(s_step_timer && !s_stale);
  elapse(29500);
  assert(s_step_timer);
  unsigned advances = s_draws;
  elapse(500);
  assert(!s_step_timer && s_draws == advances && sends == requests);
  bool last_pose[16][32];
  memcpy(last_pose, pet_lcd(), sizeof(last_pose));
  assert(memchr(last_pose, 1, sizeof(last_pose)));
  focus_changed(false);
  focus_changed(true);
  assert(!s_step_timer);
  packet(BLANK, 0, SITTER, 1, 2);
  assert(!s_step_timer && !memcmp(last_pose, pet_lcd(), sizeof(last_pose)));
  packet(AFTER, 0, SITTER, 1, 2);
  assert(s_step_timer && pet_lcd()[0][16]);
  // An expiring sitter shift wins over the maximum bridge lifetime.
  timed_packet(BLANK, 0, SITTER, 1, 2, 1);
  elapse(60000);
  assert(!s_step_timer && !sitter_active() && !s_stale);
}

static void idle_limits(void) {
  // Idle faces have no pose timer. The next normal callback must still
  // retire an expired walk before activating playback or sending telemetry.
  for (int light = 0; light <= 1; ++light) {
    begin_walk(ON_LIGHT);
    int requests = sends;
    for (int i = 0; i < 2; ++i) {
      elapse(60000);
      tick_handler(NULL, MINUTE_UNIT);
      packet(BLANK, 0, SITTER, 1, 2);
      assert(!s_step_timer && on_light);
    }
    if (light) {
      elapse(31000);
      on_light(true);
      assert(!s_step_timer && !on_light && !s_motion.count);
      elapse(29000);
    } else {
      elapse(60000);
    }
    tick_handler(NULL, MINUTE_UNIT);
    assert(sends == requests + 3 && !sent_draws && !((sent_word >> 16) & 255));
    assert(!s_step_timer && !on_light && !s_motion.count);
  }
}

static void automatic_limits(void) {
  begin_walk(AUTO);
  int requests = sends, vibrations = buzzes;
  elapse(60000);
  // The server may sample a care before the attention bit clears.
  packet(BLANK, MOTION_ATTENTION, SITTER, 1, 2);
  assert(!s_step_timer && on_light && on_tap);
  assert(s_showingAttentionIcon && buzzes == vibrations);
  on_light(true);
  assert(s_step_timer);
  elapse(250);
  battery_changed((BatteryChargeState){10, false, false});
  packet(BLANK, 0, SITTER, 1, 2);
  assert(!s_step_timer && !on_light && !on_tap);
  // Charging can resume playback, but cannot extend the walk's lifetime.
  elapse(60000);
  packet(MENU, 0, SITTER, 1, 2);
  assert(!s_step_timer);
  battery_changed((BatteryChargeState){10, true, true});
  assert(s_step_timer);
  elapse(31000);
  assert(!s_step_timer && !s_motion.count);
  battery_changed(battery);
  assert(!s_step_timer && !on_light && !on_tap);
  packet(AFTER, 0, SITTER, 1, 2);
  assert(!s_step_timer && on_light && on_tap && pet_lcd()[0][16]);
  assert(sends == requests && buzzes == vibrations);
}

static void modes(void) {
  begin_walk(STILL);
  packet(BLANK, 0, SITTER, 1, 2);
  elapse(5000);
  assert(!s_step_timer && pet_lcd()[0][0]);
  begin_walk(ON_GESTURE);
  elapse(60000);
  packet(BLANK, 0, SITTER, 1, 2);
  assert(!s_step_timer && on_tap);
  on_tap(0, 1);
  assert(s_step_timer && pet_lcd()[0][1]);
  // A second interruption midway through a pose must not restart its
  // deadline, spend another half second, or extend the gesture budget.
  elapse(250);
  unsigned due = s_step_timer->due, remaining = s_glance_ms;
  packet(MENU, 0, SITTER, 1, 2);
  assert(s_step_timer && s_step_timer->due == due && s_glance_ms == remaining);
  elapse(250);
  assert(pet_lcd()[0][2]);
  elapse(GLANCE_MS);
  assert(!s_step_timer);
}

static void boundaries(void) {
  // Neither stale data nor a different pet may inherit the previous walk.
  const int cases[][4] = {
    { 0, 0, 1, 2 },
    { MOTION_STALE, SITTER, 1, 2 }, { MOTION_PAUSED, SITTER, 1, 2 },
    { 0, SITTER | 1, 1, 2 }, { 0, SITTER | 2, 1, 2 }, { 0, SITTER | 8, 1, 2 },
    { 0, SITTER | 32, 1, 2 }, { 0, SITTER | 64, 1, 2 }, { 0, SITTER | 128, 1, 2 },
    { 0, SITTER, 2, 2 }, { 0, SITTER, 1, 3 }
  };
  for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
    begin_walk(ALWAYS);
    packet(BLANK, cases[i][0], cases[i][1], cases[i][2], cases[i][3]);
    assert(!s_step_timer);
    packet(BLANK, 0, SITTER, 1, 2);
    assert(!s_step_timer);
  }
  begin_walk(ALWAYS);
  connect_face(false, ALWAYS);
  connect_face(true, ALWAYS);
  packet(BLANK, 0, SITTER, 1, 2);
  assert(!s_step_timer && !pet_lcd()[0][0] && !s_has_image);
  begin_walk(ALWAYS);
  elapse(EXPIRE_MS);
  packet(BLANK, 0, SITTER, 1, 2);
  assert(!s_step_timer);
}

int main(void) {
  init();
  interruption(BLANK);
  interruption(MENU);
  limit();
  idle_limits();
  modes();
  automatic_limits();
  boundaries();
  deinit();
  for (int i = 0; i < TIMER_SLOTS; ++i) assert(!timers[i].callback);
  puts("Sitter interruption, restoration, age limit, power modes and unsafe transitions OK");
  return 0;
}
