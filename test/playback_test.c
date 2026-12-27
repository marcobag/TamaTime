// cc -std=gnu99 -Itest/stub test/playback_test.c TamaTime/src/c/motion.c -o /tmp/playback_test
// Exercise the watchface's actual handlers against a deterministic, offline clock.
#include <stdio.h>
#include <pebble.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main watchface_main
#include "../TamaTime/src/c/tamagotchi_face.c"
#undef main
#pragma GCC diagnostic pop

static void option(DictionaryIterator *it, int key, uint8_t value) {
  it->field[key].length = 1;
  it->field[key].value->uint8 = value;
}

static void settings_message(bool configured, uint8_t mode) {
  DictionaryIterator it = {0};
  option(&it, MESSAGE_KEY_JSReady, 1);
  option(&it, MESSAGE_KEY_Configured, configured);
  option(&it, MESSAGE_KEY_MotionMode, mode);
  prv_inbox_received_handler(&it, NULL);
}

static void power(uint8_t percent, bool charging, bool plugged) {
  battery = (BatteryChargeState){percent, charging, plugged};
  battery_changed(battery);
}

// Six 500 ms steps at x=0..5 with a closing marker at x=0, or a still at x=7.
static void motion_packet(DictionaryIterator *it, uint8_t flags, bool walking) {
  Tuple *packet = &it->field[MESSAGE_KEY_MotionData];
  packet->type = TUPLE_BYTE_ARRAY;
  packet->length = walking ? 87 : 70;
  uint8_t *b = packet->value->data;
  b[0] = 1;
  b[1] = flags;
  b[2] = 1;
  b[3] = 2;
  b[4] = walking ? 128 : 1;
  if (walking) {
    b[68] = 1;
    b[69] = 7;
    b[70] = b[71] = b[72] = 1;
    for (int i = 0; i < 7; ++i) {
      b[73 + 2 * i] = i % 6;
      b[74 + 2 * i] = 0x90;
    }
  }
}

static void receive(uint8_t flags, bool walking) {
  DictionaryIterator it = {0};
  motion_packet(&it, flags, walking);
  prv_inbox_received_handler(&it, NULL);
}

static void continuous(void) {
  settings_message(true, ALWAYS);
  receive(0, true);
  assert(s_step_timer && !on_tap && pet_lcd()[0][0]);
  // No gesture needed. Crossing a minute must not restart at pose zero.
  elapse(60500);
  assert(pet_lcd()[0][1] && sends == 0);
  tick_handler(NULL, MINUTE_UNIT);
  tick_handler(NULL, SECOND_UNIT);
  assert(sends == 1);
  // Model 7, six usable poses, always on, 80%, 121 actual advances.
  assert(sent_word == 0x60067250u && sent_draws == 121 && !s_draws);
  receive(0, true);
  assert(pet_lcd()[0][1]);
  // Preferences (including a manual sky) can arrive between two LCD poses.
  // The remaining time of the current pose and the minute cadence must survive.
  elapse(400);
  settings_message(true, ALWAYS);
  assert(pet_lcd()[0][1] && sends == 1);
  elapse(100);
  assert(pet_lcd()[0][2] && sends == 1);
  focus_changed(false);
  elapse(1500);
  assert(!s_step_timer && pet_lcd()[0][2]);
  receive(0, true);
  assert(!s_step_timer);
  focus_changed(true);
  assert(s_step_timer);
  time_t fresh = time(NULL);
  assert(s_last_sync == fresh);
  elapse(EXPIRE_MS - 1);
  assert(!s_stale && s_step_timer);
  elapse(1);
  assert(s_stale && !s_step_timer && !on_tap);
  assert(s_last_sync == fresh);
  focus_changed(false);
  focus_changed(true);
  assert(!s_step_timer && sends == 1);
  receive(0, true);
  assert(s_step_timer && !s_stale);
  assert(s_last_sync == time(NULL) && s_last_sync > fresh);
  receive(0, false);
  assert(!s_step_timer && pet_lcd()[0][7]);
}

static void legacy(void) {
  receive(0, true);
  assert(s_step_timer);
  DictionaryIterator it = {0};
  Tuple *ram = &it.field[MESSAGE_KEY_STATEmemory];
  ram->type = TUPLE_BYTE_ARRAY;
  ram->length = MEM_BUFFER_SIZE - 1;
  ram->value->data[320] = 2;
  option(&it, MESSAGE_KEY_STATEshowing_attention_icon, 0);
  prv_inbox_received_handler(&it, NULL);
  assert(s_step_timer); // truncated legacy payload was discarded
  ram->length = MEM_BUFFER_SIZE;
  prv_inbox_received_handler(&it, NULL);
  assert(!s_step_timer && pet_lcd()[1][0] && !pet_lcd()[0][0]);
}

static void taps(void) {
  settings_message(true, ON_GESTURE);
  receive(0, true);
  int before = sends;
  assert(on_tap && !s_step_timer && pet_lcd()[0][0]);
  on_tap(0, 1);
  assert(s_step_timer && pet_lcd()[0][1]);
  elapse(1000);
  on_tap(0, 1);
  elapse(3000);
  assert(!s_step_timer);
  on_tap(0, 1); // cooldown
  assert(!s_step_timer);
  elapse(4000);
  on_tap(0, 1);
  assert(s_step_timer);
  power(10, false, false);
  assert(!s_step_timer && !on_tap);
  power(10, true, true);
  assert(on_tap);
  focus_changed(false);
  assert(!on_tap);
  focus_changed(true);
  assert(on_tap);
  settings_message(true, STILL);
  assert(!on_tap && !s_step_timer);
  receive(0, true);
  assert(!s_step_timer && pet_lcd()[0][0] && sends == before);
}

static void light(void) {
  power(11, false, false);
  elapse(8000); // previous wrist motion is outside the debounce window
  settings_message(true, ON_LIGHT);
  receive(0, true);
  int before = sends;
  assert(on_light && !on_tap && !s_draws && !s_step_timer);
  on_light(false);
  assert(!s_draws && !s_step_timer);
  on_light(true);
  assert(s_draws == 1 && s_step_timer && pet_lcd()[0][1]);
  elapse(500);
  on_light(false);
  on_light(true); // another edge with a timer pending must not extend playback
  elapse(3500);
  assert(s_draws == 8 && !s_step_timer);
  on_light(true);
  assert(!s_step_timer);
  elapse(4000);
  on_light(true);
  assert(s_draws == 9 && s_step_timer);
  focus_changed(false);
  assert(!on_light && !s_step_timer);
  elapse(8000);
  focus_changed(true);
  assert(on_light && !s_step_timer && s_draws == 9);
  on_light(true);
  power(10, false, false);
  assert(!on_light && !s_step_timer && s_draws == 10);
  power(10, false, true);
  assert(on_light && !s_step_timer);
  elapse(8000);
  on_light(true);
  assert(s_step_timer && s_draws == 11);
  elapse(EXPIRE_MS);
  assert(s_stale && !on_light && !s_step_timer && sends == before);
}

static void telemetry(void) {
  settings_message(true, STILL);
  power(77, true, true);
  DictionaryIterator it = {0};
  option(&it, MESSAGE_KEY_Configured, 1);
  option(&it, MESSAGE_KEY_MotionMode, ON_LIGHT);
  option(&it, MESSAGE_KEY_UseSeconds, 1);
  option(&it, MESSAGE_KEY_SwapScreens, 1);
  prv_inbox_received_handler(&it, NULL);
  receive(0, true);
  assert(on_light && !s_draws);
  on_light(true);
  int before = sends;
  fail_begin = true;
  requestStateFromServer();
  assert(sends == before && s_draws == 1);
  fail_begin = false;
  fail_send = true;
  requestStateFromServer();
  assert(sends == before + 1 && sent_draws == 1 && s_draws == 1);
  elapse(500);
  fail_send = false;
  requestStateFromServer();
  // Large pet, six steps, model 7, seconds, light, plugged and charging, 77%.
  assert(sent_word == 0x61067fcdu && sent_draws == 2 && !s_draws);
  s_draws = UINT16_MAX;
  elapse(500);
  assert(s_draws == UINT16_MAX);
  power(100, false, true);
  requestStateFromServer();
  assert(sent_word == 0x61067f64u && sent_draws == UINT16_MAX && !s_draws);
  assert(sends == before + 3);
  settings_message(true, STILL);
  assert(!on_light && !s_step_timer);
  power(80, false, false);
}

static void automatic(void) {
  power(83, false, false);
  settings_message(true, AUTO);
  receive(0, true);
  elapse(9000);
  assert(on_light && on_tap && !s_step_timer && !s_draws);
  int before = sends;
  on_light(true);
  elapse(12000);
  assert(s_draws == 24 && !s_step_timer);
  power(20, false, false);
  assert(!on_light && on_tap);
  on_tap(0,1);
  elapse(5000);
  assert(!s_step_timer && s_draws == 32);
  power(10, false, false);
  assert(!on_light && !on_tap);
  elapse(10000);
  assert(s_draws == 32 && !s_step_timer);
  power(10, true, true);
  elapse(15000);
  assert(s_draws == 62 && s_step_timer && !on_light && !on_tap);
  power(80, false, false);
  assert(!s_step_timer && on_light && on_tap && sends == before);
  requestStateFromServer();
  assert((sent_word & 0xf8000600u) == 0x68000000u && sent_draws == 62);
  on_tap(0,1);
  focus_changed(false);
  assert(!on_light && !on_tap && !s_step_timer);
  focus_changed(true);
  assert(on_light && on_tap && !s_step_timer);
  receive(0, false);
  assert(!s_step_timer && !on_light && !on_tap);
}

static void alerts(void) {
  settings_message(true, ALWAYS);
  time_t sync = s_last_sync;
  elapse(1000);
  receive(MOTION_STALE | MOTION_ATTENTION, true);
  assert(s_stale && !s_step_timer && !buzzes);
  receive(MOTION_PAUSED | MOTION_ATTENTION, true);
  assert(!s_step_timer && !buzzes);
  assert(s_last_sync == sync);
  quiet_time = true;
  receive(MOTION_ATTENTION, true);
  assert(s_showingAttentionIcon && !buzzes);
  quiet_time = false;
  receive(MOTION_ATTENTION, true);
  assert(s_showingAttentionIcon && !buzzes); // no delayed buzz
  receive(0, true);
  assert(!s_showingAttentionIcon);
  receive(MOTION_ATTENTION, true);
  assert(s_step_timer && !s_stale && buzzes == 1);
  elapse(EXPIRE_MS);
  receive(MOTION_ATTENTION, true);
  receive(MOTION_ATTENTION, false);
  assert(!s_step_timer && buzzes == 1);
  receive(0, false);
  receive(MOTION_ATTENTION, true);
  assert(buzzes == 2);
  settings_message(false, ALWAYS);
  assert(!s_last_sync);
  assert(!s_step_timer && !s_expiry && !on_tap && !s_showingAttentionIcon);
  int before = sends;
  receive(MOTION_ATTENTION, true);
  elapse(60000);
  tick_handler(NULL, MINUTE_UNIT);
  assert(!s_step_timer && !s_expiry && buzzes == 2 && sends == before);
}

static void compact_settings(void) {
  power(60,false,false);
  settings_message(true,STILL);
  receive(0,false);
  const int before=sends;
  assert(pet_lcd()[0][7]);
  DictionaryIterator it={0};
  option(&it,MESSAGE_KEY_Configured,1);
  option(&it,MESSAGE_KEY_UseSeconds,1);
  option(&it,MESSAGE_KEY_SwapScreens,1);
  Tuple *prefs=&it.field[MESSAGE_KEY_DialPrefs];
  prefs->type=TUPLE_UINT;
  prefs->length=4;
  uint32_t bits=(1u<<20) | (1u<<14) | (1u<<7) | (2u<<5) | (6u<<2) | 3;
  prefs->value->uint32=bits;
  prv_inbox_received_handler(&it,NULL);
  assert(time_units==SECOND_UNIT && !s_time_on_big_screen);
  assert(persist_read_bool(USE_SECONDS_KEY));
  assert(!s_prefs.leading_zero && s_prefs.english && s_prefs.date==6 && s_prefs.battery==3);
  assert(!dial_24h(s_prefs,true) && s_prefs.low_power);
  power(20,false,false);
  assert(time_units==MINUTE_UNIT && s_seconds_requested);
  power(20,false,true);
  assert(time_units==SECOND_UNIT && !s_step_timer);
  option(&it,MESSAGE_KEY_SwapScreens,0);
  prefs->value->uint32=1u<<28; // Ignore an invalid word, still apply the size.
  prv_inbox_received_handler(&it,NULL);
  assert(s_time_on_big_screen && pet_lcd()[0][7] && s_has_image);
  assert((uint32_t)persist_read_int(DIAL_KEY)==bits && sends==before);
  option(&it,MESSAGE_KEY_UseSeconds,0);
  prv_inbox_received_handler(&it,NULL);
  assert(!s_seconds_requested && time_units==MINUTE_UNIT && !persist_read_bool(USE_SECONDS_KEY));
  assert(sends==before);
  settings_message(false,STILL);
}

static uint8_t *sitter_packet(DictionaryIterator *it, bool walking, uint16_t minutes) {
  motion_packet(it, 0, walking);
  Tuple *tuple = &it->field[MESSAGE_KEY_ContextData];
  tuple->type = TUPLE_BYTE_ARRAY;
  tuple->length = 13;
  uint8_t *c = tuple->value->data;
  c[0] = 1;
  c[1] = 2;
  c[2] = 3;
  c[5] = 4;
  c[11] = (uint8_t)minutes;
  c[12] = (uint8_t)(minutes >> 8);
  return c;
}

static void seconds_recovery(void) {
  settings_message(true,STILL);
  DictionaryIterator it={0};
  option(&it,MESSAGE_KEY_Configured,1);
  option(&it,MESSAGE_KEY_UseSeconds,1);
  const int before=sends, vibrations=buzzes;
  prv_inbox_received_handler(&it,NULL);
  assert(s_first_second && time_units==SECOND_UNIT);
  tick_handler(NULL,0); // Subscription callback is not proof of a ticking clock.
  assert(s_first_second);
  tick_handler(NULL,SECOND_UNIT);
  assert(!s_first_second);
  prv_inbox_received_handler(&it,NULL);
  assert(!s_first_second); // Same preference must never rearm the guard.
  option(&it,MESSAGE_KEY_UseSeconds,0);
  prv_inbox_received_handler(&it,NULL);
  assert(!s_first_second && time_units==MINUTE_UNIT);
  option(&it,MESSAGE_KEY_UseSeconds,1);
  prv_inbox_received_handler(&it,NULL);
  elapse(4250);
  assert(s_first_second && s_recovery_left==56);
  tick_handler(NULL,SECOND_UNIT);
  assert(!s_first_second && sends==before && buzzes==vibrations);
  power(15,false,false);
  assert(!s_first_second && time_units==MINUTE_UNIT);
  power(80,false,false);
  assert(s_first_second && time_units==SECOND_UNIT);
  focus_changed(false);
  assert(!s_first_second);
  focus_changed(true);
  power(15,false,false);
  power(80,false,false);
  elapse(61000);
  assert(!s_first_second && s_recovery_left==0 && sends==before && buzzes==vibrations);
  option(&it,MESSAGE_KEY_UseSeconds,0);
  prv_inbox_received_handler(&it,NULL);
  settings_message(false,STILL);
}

static void sitter_receipts(void) {
  settings_message(true, ALWAYS);
  const int before = sends, vibrations = buzzes;
  DictionaryIterator it = {0};
  uint8_t *c = sitter_packet(&it, true, 480);
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_remaining() == 480 && on_tap && !sitter_notice());
  c[1] = c[2] = 4; // Changes to the hearts alone cannot prove automatic care.
  prv_inbox_received_handler(&it, NULL);
  assert(!s_notice_timer && s_detail[1] == 4 && s_detail[2] == 4);

  it.field[MESSAGE_KEY_ContextData].length = 18;
  c[13] = 1; // Zero is a valid low word of an event timestamp.
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_notice() == 1 && !strcmp(sitter_label(1), "PASTO"));
  on_tap(0, 1);
  assert(sitter_peek() && s_step_timer && s_expiry && s_notice_timer);
  elapse(4999);
  assert(sitter_peek() && sitter_notice() == 1);
  on_tap(0, 1);
  prv_inbox_received_handler(&it, NULL); // Neither timer may restart.
  elapse(1);
  assert(!sitter_peek() && !s_detail_timer && sitter_notice() == 1);
  elapse(1000);
  prv_inbox_received_handler(&it, NULL);
  assert(!sitter_notice() && !s_notice_timer && s_step_timer);
  c[17] = 0xfe; // Same action, different identifier.
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_notice() == 1 && s_sitter.last_id == 0xfe000000u);
  elapse(2000);
  on_tap(0, 1);
  assert(sitter_peek());
  focus_changed(false);
  assert(!s_detail_timer && !s_notice_timer && !s_step_timer && !on_tap);
  focus_changed(true);
  prv_inbox_received_handler(&it, NULL);
  assert(on_tap && s_step_timer && !sitter_notice());
  assert(sends == before && buzzes == vibrations);
  settings_message(false, ALWAYS);
  assert(!sitter_active() && !s_expiry && !on_tap);
}

static void sitter_shift(void) {
  // Start at 23:59:58. The end time must be stable across midnight.
  const unsigned day = 86400000;
  elapse((2 * day - 2000 - now_ms % day) % day);
  settings_message(true, STILL);
  const int before = sends, vibrations = buzzes;
  DictionaryIterator it = {0};
  uint8_t *c = sitter_packet(&it, false, 6);
  c[5] |= 1; // Asleep, without a playable sequence.
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_active() && !sitter_ending() && on_tap && !s_step_timer);
  on_tap(0, 1);
  char text[16];
  for (int i = 0; i < 2; ++i) {
    time_t now = time(NULL);
    sitter_time(text, sizeof(text), localtime(&now), false);
    assert(sitter_peek() && !strcmp(text, "TATA 00:05"));
    elapse(2500);
  }
  assert(!sitter_peek() && !s_step_timer);
  c[11] = 5;
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_ending() && sitter_notice() == SITTER_WARNING);
  elapse(6000);
  c[11] = 4;
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_ending() && !s_notice_timer && !sitter_notice());
  c[11] = 1;
  prv_inbox_received_handler(&it, NULL);
  elapse(60000);
  assert(!sitter_active() && !sitter_ending() && !s_stale);
  c[11] = c[12] = 255;
  prv_inbox_received_handler(&it, NULL);
  on_tap(0, 1);
  time_t now = time(NULL);
  sitter_time(text, sizeof(text), localtime(&now), true);
  assert(sitter_peek() && !sitter_ending() && !strcmp(text, "MANUALE"));
  elapse(EXPIRE_MS);
  assert(s_stale && !sitter_active() && !on_tap && !s_detail_timer && !s_notice_timer);
  assert(sends == before && buzzes == vibrations);
}

static void sitter_guards(void) {
  DictionaryIterator it = {0};
  uint8_t *c = sitter_packet(&it, false, 60);
  Tuple *tuple = &it.field[MESSAGE_KEY_ContextData];
  uint8_t *flags = &it.field[MESSAGE_KEY_MotionData].value->data[1];
  tuple->length = 18;
  c[13] = 3;
  c[6] = 1;
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_active() && !sitter_notice());
  c[6] = 0;
  prv_inbox_received_handler(&it, NULL);
  assert(!s_notice_timer); // Never replay a receipt suppressed by a need.
  quiet_time = true;
  *flags = MOTION_ATTENTION;
  c[14]++;
  prv_inbox_received_handler(&it, NULL);
  assert(s_showingAttentionIcon && sitter_active() && !sitter_notice());
  quiet_time = false;
  *flags = 0;
  c[14]++;
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_notice() == 3 && !s_sitter.raised && !s_step_timer);
  for (int i = 0; i < 2; ++i) {
    *flags = i ? MOTION_STALE : MOTION_PAUSED;
    prv_inbox_received_handler(&it, NULL);
    assert(!sitter_active() && !s_notice_timer && !on_tap);
  }
  *flags = 0;
  const uint8_t invalid[] = {0, 4|8, 4|32, 4|64, 4|128};
  for (unsigned i = 0; i < sizeof(invalid); ++i) {
    c[5] = invalid[i];
    prv_inbox_received_handler(&it, NULL);
    assert(!sitter_active() && !s_notice_timer && pet_lcd()[0][7]);
  }
  c[5] = 4;
  c[11] = 0;
  prv_inbox_received_handler(&it, NULL);
  assert(!sitter_active() && !s_notice_timer);
  c[11] = 0xa1;
  c[12] = 5; // 1441 minutes: one more than a full day.
  prv_inbox_received_handler(&it, NULL);
  assert(!sitter_active() && !s_notice_timer);
  c[11] = 0xa0;
  c[13] = 8; // A sender cannot turn an unknown action into a warning.
  prv_inbox_received_handler(&it, NULL);
  assert(sitter_remaining() == 1440 && !s_notice_timer);
  tuple->length = 17;
  prv_inbox_received_handler(&it, NULL);
  assert(!sitter_active() && !on_tap && !s_detail[0]);
  tuple->length = 18;
  c[13] = 5;
  prv_inbox_received_handler(&it, NULL);
  on_tap(0, 1);
  assert(sitter_peek() && sitter_notice() == 5);
  settings_message(false, STILL);
  assert(!sitter_active() && !s_detail_timer && !s_notice_timer && !on_tap);
}

int main(void) {
  // Cold start with a saved configuration, even if JSReady never arrives.
  persist_write_bool(CONFIGURED_KEY, true);
  persist_write_bool(32, true); // 5.5 footer seconds must stay retired even offline.
  init();
  assert(!s_seconds_requested && time_units==MINUTE_UNIT);
  assert(s_stale && !sends);
  elapse(60000);
  tick_handler(NULL, MINUTE_UNIT);
  assert(sends == 1 && s_stale);
  assert(sent_word == 0x60007050u && !sent_draws);
  sends = 0;
  continuous();
  legacy();
  taps();
  light();
  telemetry();
  automatic();
  alerts();
  compact_settings();
  seconds_recovery();
  sitter_receipts();
  sitter_shift();
  sitter_guards();
  deinit();
  assert(!on_tap && !on_light);
  for (int i = 0; i < TIMER_SLOTS; ++i) assert(!timers[i].callback);
  puts("Playback, sync, battery, gestures, backlight, focus, expiry, quiet time and sitter OK");
  return 0;
}
