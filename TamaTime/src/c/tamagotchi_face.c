#include <pebble.h>
#include "motion.h"

#define MEM_BUFFER_SIZE 464
#define LCD_WIDTH 32
#define LCD_HEIGHT 16
#define VRAM_SIZE 77
#define BYTES_PER_LINE 32
#define BITS_PER_BYTE 8
enum { USE_SECONDS_KEY = 32, TIME_ON_BIG_SCREEN_KEY, CONFIGURED_KEY, MOTION_MODE_KEY, ALERT_KEY, STUDIO_KEY, LOOK_KEY, DIAL_KEY };
enum { ON_GESTURE, ALWAYS, STILL, ON_LIGHT, AUTO };
enum { GLANCE_MS = 4000, EXPIRE_MS = 125000 };

static Window *s_main_window;
static BitmapLayer *s_background_layer;
static Layer *s_screen_layer, *s_small_screen_layer;
static GBitmap *s_bitmap_bg;
static TimeUnits time_units;
static bool s_showingAttentionIcon, s_configured, s_swap;
static bool s_time_on_big_screen = true;
static bool s_screen_buffer[LCD_HEIGHT][LCD_WIDTH], s_small_screen_buffer[LCD_HEIGHT][LCD_WIDTH];
static Motion s_motion;
static AppTimer *s_step_timer, *s_expiry;
static uint8_t s_mode, s_index;
static uint16_t s_glance_ms;
static bool s_stale, s_low, s_listening;
static bool s_focused = true;
static time_t s_last_gesture;
static int s_prev_minute = -1;
static uint16_t s_draws;
static BatteryChargeState s_power;
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define HAS_STUDIO
#include "dial_prefs.h"
static DialPrefs s_prefs;
static bool s_seconds_requested, s_phone_connected;
static AppTimer *s_lost_timer;
static time_t s_last_short_vibe;
static uint8_t s_studio;
static bool s_has_image, s_look;
static AppTimer *s_detail_timer;
static uint8_t s_detail[13], s_weather[6];
static time_t s_last_look, s_celebrate, s_sky_at;
static bool s_was_alive;
static Layer *s_dial;
static void select_layout(void);
#else
static Layer *s_icons_layer;
static GBitmap *s_bitmap_icon8;
#endif
#if defined(HAS_STUDIO) || defined(PBL_PLATFORM_FLINT) || defined(TEST_BACKLIGHT)
#define HAS_LIGHT
static bool s_listening_light;
#endif
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
// Session only. Never write a timestamp to flash on the minute tick.
static time_t s_last_sync;
#endif

static bool automatic_on_battery(void) {
  return s_mode == AUTO && !s_power.is_charging && !s_power.is_plugged;
}

static bool glancing(void) {
  return s_mode == ON_GESTURE || s_mode == ON_LIGHT || automatic_on_battery();
}

static uint8_t supported_mode(uint8_t mode) {
#ifdef HAS_LIGHT
  if (mode == ON_LIGHT || mode == AUTO) return mode;
#endif
  return mode <= STILL ? mode : ON_GESTURE;
}

static void refresh_status(void) {
#ifdef HAS_STUDIO
  layer_mark_dirty(s_dial);
#else
  layer_mark_dirty(s_icons_layer);
#endif
}

static void requestStateFromServer(void);
static void update_time(bool (*screen)[LCD_WIDTH]);
static void tick_handler(struct tm *tick_time, TimeUnits units_changed);

static bool (*pet_lcd(void))[LCD_WIDTH] {
  return s_time_on_big_screen ? s_small_screen_buffer : s_screen_buffer;
}

static void refresh_pet(void) {
#ifdef HAS_STUDIO
  layer_mark_dirty(s_dial);
#else
  layer_mark_dirty(s_time_on_big_screen ? s_small_screen_layer : s_screen_layer);
#endif
}

static void refresh_clock(void) {
  update_time(s_time_on_big_screen ? s_screen_buffer : s_small_screen_buffer);
}

static void cancel_timer(AppTimer **timer) {
  if (*timer) app_timer_cancel(*timer);
  *timer = NULL;
}

#ifdef HAS_STUDIO
static TimeUnits effective_tick(void) {
  return dial_seconds(s_prefs, s_seconds_requested, s_power.charge_percent,
                      s_power.is_charging || s_power.is_plugged) ? SECOND_UNIT : MINUTE_UNIT;
}

static void update_tick(void) {
  TimeUnits next=effective_tick();
  if (next==time_units) return;
  tick_timer_service_unsubscribe();
  time_units=next;
  tick_timer_service_subscribe(next,tick_handler);
}

// Optional signals use system events and an existing minute boundary. Only a
// genuine loss arms a single delayed check, cancelled on reconnection.
static void short_signal(void) {
  time_t now=time(NULL);
  if (!s_focused || quiet_time_is_active() ||
      (now>=s_last_short_vibe && now-s_last_short_vibe<45) ||
      (now>=s_last_gesture && now-s_last_gesture<2)) return;
  s_last_short_vibe=s_last_gesture=now;
  vibes_short_pulse();
}

static void report_lost(void *data) {
  s_lost_timer=NULL;
  if (s_prefs.disconnect_vibe && !s_phone_connected &&
      !connection_service_peek_pebble_app_connection()) short_signal();
}

static void phone_connection(bool connected) {
  if (s_phone_connected==connected) return;
  s_phone_connected=connected;
  cancel_timer(&s_lost_timer);
  if (!connected && s_prefs.disconnect_vibe && s_focused)
    s_lost_timer=app_timer_register(15000,report_lost,NULL);
  if (s_prefs.disconnect==1) refresh_status();
}

static void apply_preferences(DictionaryIterator *it) {
  Tuple *value=dict_find(it,MESSAGE_KEY_DialPrefs);
  if (!value || (value->type!=TUPLE_UINT && value->type!=TUPLE_INT)) return;
  uint32_t bits;
  if (value->length==4) bits=value->value->uint32;
  else if (value->length==2) bits=value->value->uint16;
  else if (value->length==1) bits=value->value->uint8;
  else return;
  if (bits>>21) return;
  s_prefs=dial_unpack(bits);
  if (!s_prefs.disconnect_vibe) cancel_timer(&s_lost_timer);
  if ((uint32_t)persist_read_int(DIAL_KEY)!=bits) persist_write_int(DIAL_KEY,(int)bits);
}
#endif

static void refresh_background(void) {
#ifdef HAS_STUDIO
  // Only allocate the plate for Originale. The two sizes share their layout
  // across connected and offline states. Never reload on an ordinary sync.
  static uint32_t loaded;
  uint32_t resource = s_studio ? 0 : s_swap ? RESOURCE_ID_BG_IMAGE_SCREEN : RESOURCE_ID_BG_IMAGE;
  if (loaded == resource && (s_bitmap_bg || !resource)) return;
  loaded = resource;
#elif defined(PBL_COLOR)
  uint32_t resource = s_configured ? RESOURCE_ID_BG_IMAGE_SCREEN : RESOURCE_ID_BG_IMAGE;
#else
  uint32_t resource = s_configured ? RESOURCE_ID_BG_IMAGE_BW_SCREEN : RESOURCE_ID_BG_IMAGE_BW;
#endif
  bitmap_layer_set_bitmap(s_background_layer, NULL);
  if (s_bitmap_bg) gbitmap_destroy(s_bitmap_bg);
  s_bitmap_bg = NULL;
#ifdef HAS_STUDIO
  if (s_studio) return;
#endif
  s_bitmap_bg = gbitmap_create_with_resource(resource);
  bitmap_layer_set_bitmap(s_background_layer, s_bitmap_bg);
}

static void schedule_step(void);

static void advance(void *data) {
  s_step_timer = NULL;
  if (!s_motion.count || s_stale || !s_focused || s_mode == STILL) return;
  if (glancing() && (!s_glance_ms || s_low)) return;
  if (s_draws < UINT16_MAX) ++s_draws;
  if (++s_index >= s_motion.count) s_index = 0;
  schedule_step();
  refresh_pet();
}

// Each timer belongs to the current pose. No timer runs at rest.
static void schedule_step(void) {
  cancel_timer(&s_step_timer);
  uint16_t hold = motion_frame(&s_motion, s_index, pet_lcd());
  if (!hold || !s_focused || s_stale || s_mode == STILL) return;
  if (glancing()) {
    if (s_low || s_glance_ms <= hold) {
      s_glance_ms = 0;
      return;
    }
    s_glance_ms -= hold;
  }
  s_step_timer = app_timer_register(hold, advance, NULL);
}

static void glance(void) {
  if (!s_motion.count || s_stale || !s_focused || s_low || s_step_timer) return;
  time_t now = time(NULL);
  if (now >= s_last_gesture && now - s_last_gesture < 8) return;
  s_last_gesture = now;
  s_glance_ms = automatic_on_battery() && s_power.charge_percent > 20 ? 12000 : GLANCE_MS;
  advance(NULL);
}

#ifdef HAS_STUDIO
static void close_details(void *data) {
  s_detail_timer = NULL;
  layer_mark_dirty(s_dial);
}

static bool can_peek(void) {
  return s_look && s_configured && s_focused && !s_stale && s_detail[0] &&
    !(s_detail[5] & 0xE0) && s_detail[1] <= 4 && s_detail[2] <= 4;
}
#endif

static void gesture(AccelAxisType axis, int32_t direction) {
#ifdef HAS_STUDIO
  time_t now = time(NULL);
  if (can_peek() && !s_detail_timer && (now < s_last_look || now - s_last_look >= 8) &&
      (now < s_last_gesture || now - s_last_gesture >= 2)) {
    s_last_look = now;
    s_detail_timer = app_timer_register(5000, close_details, NULL);
    if (s_detail_timer) layer_mark_dirty(s_dial);
  }
#endif
  if (s_mode == ON_GESTURE || automatic_on_battery()) glance();
}

#ifdef HAS_LIGHT
static void light_changed(bool on) {
  if (on && (s_mode == ON_LIGHT || (automatic_on_battery() && s_power.charge_percent > 20))) glance();
}
#endif

static void update_listening(void) {
  bool ready = s_motion.count && !s_stale && s_focused && !s_low;
  bool tap = ready && (s_mode == ON_GESTURE || automatic_on_battery());
#ifdef HAS_STUDIO
  tap |= can_peek();
#endif
  if (tap != s_listening) {
    if (tap) accel_tap_service_subscribe(gesture);
    else accel_tap_service_unsubscribe();
    s_listening = tap;
  }
#ifdef HAS_LIGHT
  bool light = ready && (s_mode == ON_LIGHT || (automatic_on_battery() && s_power.charge_percent > 20));
  if (light != s_listening_light) {
    if (light) backlight_service_subscribe(light_changed);
    else backlight_service_unsubscribe();
    s_listening_light = light;
  }
#endif
}

static void suspend_playback(void) {
  cancel_timer(&s_step_timer);
  s_glance_ms = 0;
}

static void focus_changed(bool focused) {
  s_focused = focused;
#ifdef HAS_STUDIO
  if (!focused) { cancel_timer(&s_detail_timer); cancel_timer(&s_lost_timer); }
  else if (!s_studio) refresh_status();
#endif
  if (!focused) suspend_playback();
  else if ((s_mode == ALWAYS || (s_mode == AUTO && !automatic_on_battery())) && s_motion.count && !s_stale) schedule_step();
  update_listening();
}

static void battery_changed(BatteryChargeState battery) {
  bool continuous = s_mode == AUTO && !automatic_on_battery();
  s_power = battery;
#ifdef HAS_STUDIO
  update_tick();
  refresh_status();
#endif
  s_low = !battery.is_charging && !battery.is_plugged && battery.charge_percent <= 10;
  if ((s_low && glancing()) || (automatic_on_battery() && (continuous ||
      (battery.charge_percent <= 20 && s_glance_ms > GLANCE_MS)))) suspend_playback();
  if (s_mode == AUTO && !automatic_on_battery() && !continuous && s_motion.count && !s_stale) {
    s_glance_ms = 0;
    schedule_step();
  }
  update_listening();
}

static void expire(void *data) {
  s_expiry = NULL;
#ifdef HAS_STUDIO
  cancel_timer(&s_detail_timer);
#endif
  s_stale = true;
  suspend_playback();
  update_listening();
  refresh_status();
}

static void mark_received(bool attention, uint8_t flags) {
#ifdef HAS_STUDIO
  s_has_image = true;
#endif
  cancel_timer(&s_expiry);
  s_stale = (flags & MOTION_STALE) != 0;
  if (!s_stale) {
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
    if (!(flags & MOTION_PAUSED)
#ifdef HAS_STUDIO
        && !(s_detail[0] && (s_detail[5] & 128))
#endif
    ) s_last_sync = time(NULL);
#endif
    s_expiry = app_timer_register(EXPIRE_MS, expire, NULL);
    if (!s_expiry) s_stale = true;
  }
  if (!s_stale && !(flags & MOTION_PAUSED) && attention != s_showingAttentionIcon) {
    s_showingAttentionIcon = attention;
    persist_write_bool(ALERT_KEY, attention);
    if (attention && !quiet_time_is_active()
#ifdef HAS_STUDIO
        && s_prefs.pet_vibe
#endif
    ) {
      // A vibration can trigger older firmware's tap detector.
      s_last_gesture = time(NULL);
      vibes_long_pulse();
    }
  }
  refresh_status();
  update_listening();
}

static void accept_motion(const uint8_t *bytes, uint16_t len, DictionaryIterator *iter) {
  bool moving = s_motion.count && !s_stale;
  uint8_t profile = s_motion.profile, stage = s_motion.stage;
  if (!motion_parse(&s_motion, bytes, len)) return;
#ifdef HAS_STUDIO
  Tuple *detail = dict_find(iter, MESSAGE_KEY_ContextData);
  Tuple *weather = dict_find(iter, MESSAGE_KEY_WeatherData);
  memset(s_detail, 0, sizeof(s_detail));
  if (detail && detail->type == TUPLE_BYTE_ARRAY && detail->length == sizeof(s_detail) &&
      detail->value->uint8 == 1) memcpy(s_detail, detail->value->data, sizeof(s_detail));
  memset(s_weather, 0, sizeof(s_weather));
  if (weather && weather->type == TUPLE_BYTE_ARRAY && weather->length == sizeof(s_weather)) {
    memcpy(s_weather, weather->value->data, sizeof(s_weather));
    s_sky_at = time(NULL);
  }
  if (!s_detail[0] || (s_detail[5] & 0xE8)) cancel_timer(&s_detail_timer);
  bool alive = s_detail[0] && !(s_detail[5] & 0xE8) && !(s_motion.flags & (MOTION_STALE | MOTION_PAUSED));
  if (s_was_alive && alive && profile == s_motion.profile && stage != s_motion.stage &&
      ((stage == 1 && s_motion.stage == 2) ||
       (stage == 2 && (s_motion.stage == 3 || s_motion.stage == 4)) ||
       ((stage == 3 || stage == 4) && s_motion.stage >= 5 && s_motion.stage <= 10) ||
       (stage == 7 && s_motion.stage == 11))) s_celebrate = time(NULL);
  if (!alive || profile != s_motion.profile) s_celebrate = 0;
  s_was_alive = alive;
#endif
  bool same = moving && s_motion.count && profile == s_motion.profile && stage == s_motion.stage;
  int match = same && s_mode != STILL ? motion_match(&s_motion, pet_lcd()) : -1;
  if (!same) suspend_playback();
  s_index = match < 0 ? 0 : (uint8_t)match;
  mark_received((s_motion.flags & MOTION_ATTENTION) != 0, s_motion.flags);
  schedule_step();
  if (match < 0) refresh_pet();
}

static void save_flag(int key, bool value) {
  if (!persist_exists(key) || persist_read_bool(key) != value) persist_write_bool(key, value);
}

static void configure(DictionaryIterator *iter, bool configured) {
  Tuple *seconds = dict_find(iter, MESSAGE_KEY_UseSeconds);
  Tuple *swap = dict_find(iter, MESSAGE_KEY_SwapScreens);
  Tuple *mode = dict_find(iter, MESSAGE_KEY_MotionMode);
#ifdef HAS_STUDIO
  apply_preferences(iter);
  if (seconds && seconds->length) {
    s_seconds_requested=seconds->value->uint8!=0;
    save_flag(USE_SECONDS_KEY,s_seconds_requested);
  }
  update_tick();
#else
  if (seconds && seconds->length) {
    bool enabled = seconds->value->uint8 != 0;
    save_flag(USE_SECONDS_KEY, enabled);
    if (time_units != (enabled ? SECOND_UNIT : MINUTE_UNIT)) {
      time_units = enabled ? SECOND_UNIT : MINUTE_UNIT;
      tick_timer_service_unsubscribe();
      tick_timer_service_subscribe(time_units, tick_handler);
    }
  }
#endif
  if (swap && swap->length) {
    s_swap = swap->value->uint8 != 0;
    save_flag(TIME_ON_BIG_SCREEN_KEY, !s_swap);
  }
#ifdef HAS_STUDIO
  Tuple *studio = dict_find(iter, MESSAGE_KEY_Studio);
  if (studio && studio->length && (studio->value->uint8 & 3) <= 2) {
    uint8_t style = studio->value->uint8 & 3;
    s_look = !(studio->value->uint8 & 4);
    save_flag(LOOK_KEY, s_look);
    if (!s_look) cancel_timer(&s_detail_timer);
    if (style != s_studio) {
      s_studio = style;
      persist_write_int(STUDIO_KEY, style);
      select_layout();
    }
  }
  refresh_background();
#endif
  if (mode && mode->length && mode->value->uint8 <= AUTO &&
      s_mode != supported_mode(mode->value->uint8)) {
    s_mode = supported_mode(mode->value->uint8);
    s_draws = 0;
    persist_write_int(MOTION_MODE_KEY, s_mode);
    suspend_playback();
  }
  if (!configured) {
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
    s_last_sync = 0;
#endif
#ifdef HAS_STUDIO
    s_has_image = false;
    s_detail[0] = 0;
    s_was_alive = false;
    s_celebrate = 0;
    s_sky_at = 0;
    cancel_timer(&s_detail_timer);
#endif
    suspend_playback();
    cancel_timer(&s_expiry);
    s_motion.count = 0;
    s_draws = 0;
    s_showingAttentionIcon = s_stale = false;
    s_last_gesture = 0;
    if (persist_exists(ALERT_KEY)) persist_delete(ALERT_KEY);
    memset(pet_lcd(), 0, sizeof(s_screen_buffer));
  }
  if (s_configured != configured) {
    s_configured = configured;
    save_flag(CONFIGURED_KEY, s_configured);
    refresh_background();
    s_stale = configured;
  }
  bool big = !configured || !s_swap;
  if (big != s_time_on_big_screen) {
    bool (*old)[LCD_WIDTH] = pet_lcd();
    s_time_on_big_screen = big;
    memcpy(pet_lcd(), old, sizeof(s_screen_buffer));
  }
  if (s_motion.count) {
    if (s_mode == STILL) s_index = 0;
    schedule_step();
  }
  update_listening();
  refresh_clock();
  refresh_pet();
  refresh_status();
}

// Pixel Font
const uint8_t big_0[] = {
  0b0110,
  0b1001,
  0b1001,
  0b1001,
  0b1001,
  0b1001,
  0b0110
};

const uint8_t big_1[] = {
  0b0001,
  0b0011,
  0b0001,
  0b0001,
  0b0001,
  0b0001,
  0b0001
};

const uint8_t big_2[] = {
  0b0110,
  0b1001,
  0b0001,
  0b0010,
  0b0100,
  0b1000,
  0b1111
};

const uint8_t big_3[] = {
  0b1110,
  0b0001,
  0b0001,
  0b0110,
  0b0001,
  0b0001,
  0b1110
};

const uint8_t big_4[] = {
  0b0010,
  0b0110,
  0b1010,
  0b1010,
  0b1010,
  0b1111,
  0b0010
};

const uint8_t big_5[] = {
  0b1111,
  0b1000,
  0b1000,
  0b1110,
  0b0001,
  0b0001,
  0b1110
};

const uint8_t big_6[] = {
  0b0110,
  0b1001,
  0b1000,
  0b1110,
  0b1001,
  0b1001,
  0b0110
};

const uint8_t big_7[] = {
  0b1111,
  0b1001,
  0b1001,
  0b0001,
  0b0010,
  0b0010,
  0b0010
};

const uint8_t big_8[] = {
  0b0110,
  0b1001,
  0b1001,
  0b0110,
  0b1001,
  0b1001,
  0b0110
};

const uint8_t big_9[] = {
  0b0110,
  0b1001,
  0b1001,
  0b0111,
  0b0001,
  0b0001,
  0b0110
};

const uint8_t small_0[] = {
  0b111,
  0b101,
  0b101,
  0b101,
  0b111,
};

const uint8_t small_1[] = {
  0b001,
  0b001,
  0b001,
  0b001,
  0b001,
};

const uint8_t small_2[] = {
  0b111,
  0b001,
  0b111,
  0b100,
  0b111,
};

const uint8_t small_3[] = {
  0b111,
  0b001,
  0b111,
  0b001,
  0b111,
};

const uint8_t small_4[] = {
  0b101,
  0b101,
  0b111,
  0b001,
  0b001,
};

const uint8_t small_5[] = {
  0b111,
  0b100,
  0b111,
  0b001,
  0b111,
};

const uint8_t small_6[] = {
  0b111,
  0b100,
  0b111,
  0b101,
  0b111,
};

const uint8_t small_7[] = {
  0b111,
  0b101,
  0b001,
  0b001,
  0b001,
};

const uint8_t small_8[] = {
  0b111,
  0b101,
  0b111,
  0b101,
  0b111,
};

const uint8_t small_9[] = {
  0b111,
  0b101,
  0b111,
  0b001,
  0b111,
};

const uint8_t arrow_empty_flip[] = {
  0b001,
  0b010,
  0b100,
  0b010,
  0b001,
};

const uint8_t arrow_empty[] = {
  0b100,
  0b010,
  0b001,
  0b010,
  0b100,
};

const uint8_t arrow_full[] = {
  0b100,
  0b110,
  0b111,
  0b110,
  0b100,
};

const uint8_t am[] = {
  0b011110,
  0b100011,
  0b111111,
  0b100011,
  0b000000,
  0b110111,
  0b101011,
  0b101011,
};

const uint8_t pm[] = {
  0b111110,
  0b110001,
  0b111110,
  0b110000,
  0b000000,
  0b110111,
  0b101011,
  0b101011,
};
static void SetPixel(bool (*screen)[LCD_WIDTH], uint8_t x, uint8_t y, bool value)
{
  screen[y][x] = value;
}

static void ClearScreen(bool big_screen)
{
  if (big_screen)
  {
    memset(s_screen_buffer, 0, sizeof(s_screen_buffer));
  }
  else
  {
    memset(s_small_screen_buffer, 0, sizeof(s_small_screen_buffer));
  }
}

static void set_screen_to_last_state(const uint8_t *fullRam) { // gets screen data from memory and sets it to the screen
    uint8_t vram[VRAM_SIZE];

    memcpy(vram, fullRam + 320, VRAM_SIZE);

    uint8_t adjustedVram[VRAM_SIZE];
    int idx = 0;

    // Helper macro to copy forward
    #define COPY_RANGE(start, end) \
        for (int i = (start); i < (end); i++) { \
            adjustedVram[idx++] = vram[i]; \
        }

    // Helper macro to copy reversed
    #define COPY_RANGE_REVERSE(start, end) \
        for (int i = (end) - 1; i >= (start); i--) { \
            adjustedVram[idx++] = vram[i]; \
        }

    // Replicating your JS slices
    COPY_RANGE(0, 8);
    COPY_RANGE(9, 17);
    COPY_RANGE_REVERSE(29, 37);
    COPY_RANGE_REVERSE(20, 28);
    COPY_RANGE(40, 48);
    COPY_RANGE(49, 57);
    COPY_RANGE_REVERSE(69, 77);
    COPY_RANGE_REVERSE(60, 68);

    int totalBytes = idx;

    for (int i = 0; i < totalBytes; i++) {
        uint8_t byte = adjustedVram[i];

        int x = (i % BYTES_PER_LINE);
        int baseY = (i / BYTES_PER_LINE) * BITS_PER_BYTE;

        for (int bitIndex = 0; bitIndex < BITS_PER_BYTE; bitIndex++) {
          int bit = (byte >> bitIndex) & 1;
          int y = baseY + bitIndex;

          SetPixel(s_time_on_big_screen ? s_small_screen_buffer : s_screen_buffer, x, y, bit);
        }
    }

    refresh_pet();

    #undef COPY_RANGE
    #undef COPY_RANGE_REVERSE
}
#ifndef HAS_STUDIO
// Handles drawing icons layers
static void icons_update_proc(Layer *layer, GContext *ctx) {
  // Set the draw color
  graphics_context_set_fill_color(ctx, GColorBlack);

  // Set the compositing mode (GCompOpSet is required for transparency)
  graphics_context_set_compositing_mode(ctx, GCompOpSet);

  // Handle attention icon
  if (s_stale) {
    // A warning icon when two syncs are missing or TE4P has the game.
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
    const int x = 145, y = 131;
#else
    const int x = 119, y = 109;
#endif
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_draw_circle(ctx, GPoint(x, y), 7);
    graphics_fill_rect(ctx, GRect(x - 1, y - 5, 2, 6), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(x - 1, y + 3, 2, 2), 0, GCornerNone);
    return;
  }
  if (s_showingAttentionIcon && s_bitmap_icon8)
  {
    #if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
    graphics_draw_bitmap_in_rect(ctx, s_bitmap_icon8, GRect(12+(40*3), 120, 27, 22));
    #else
    graphics_draw_bitmap_in_rect(ctx, s_bitmap_icon8, GRect(108, 100, 22, 18));
    #endif
  }
}

// Handles drawing big screen layer
static void screen_update_proc(Layer *layer, GContext *ctx) {
  // draw new screen
  graphics_context_set_fill_color(ctx, GColorBlack);

  //draw pixels
  for (size_t h = 0; h < LCD_HEIGHT; h++)
  {
    for (size_t w = 0; w < LCD_WIDTH; w++)
    {
      if (s_screen_buffer[h][w])
      {
        #if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
        graphics_fill_rect(ctx, GRect(w * 5, h * 5, 4, 4), 0, GCornerNone);
        #else
        graphics_fill_rect(ctx, GRect(w * 4, h * 4, 3, 3), 0, GCornerNone);
        #endif
      }
    }
  }
}

// Handles drawing small screen layer
static void small_screen_update_proc(Layer *layer, GContext *ctx) {
  // draw new screen
  graphics_context_set_fill_color(ctx, GColorBlack);

  //draw pixels
  for (size_t h = 0; h < LCD_HEIGHT; h++)
  {
    for (size_t w = 0; w < LCD_WIDTH; w++)
    {
      if (s_small_screen_buffer[h][w])
      {
        #if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
        graphics_fill_rect(ctx, GRect(w * 3, h * 3, 3, 3), 0, GCornerNone);
        #else
        graphics_fill_rect(ctx, GRect(w * 2, h * 2, 2, 2), 0, GCornerNone);
        #endif
      }
    }
  }
}

#endif

static void prv_inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *configured = dict_find(iter, MESSAGE_KEY_Configured);
  if (configured && configured->length) configure(iter, configured->value->uint8 != 0);
  if (!s_configured) return;
  Tuple *packet = dict_find(iter, MESSAGE_KEY_MotionData);
  if (packet && packet->type == TUPLE_BYTE_ARRAY) {
    accept_motion(packet->value->data, packet->length, iter);
    return;
  }
  // Old Beeplet servers have no motion header. Preserve their original LCD.
  Tuple *ram = dict_find(iter, MESSAGE_KEY_STATEmemory);
  Tuple *attention = dict_find(iter, MESSAGE_KEY_STATEshowing_attention_icon);
  if (ram && ram->type == TUPLE_BYTE_ARRAY && ram->length == MEM_BUFFER_SIZE &&
      attention && attention->length) {
    suspend_playback();
    s_motion.count = 0;
#ifdef HAS_STUDIO
    s_detail[0] = 0;
    s_was_alive = false;
    cancel_timer(&s_detail_timer);
#endif
    set_screen_to_last_state(ram->value->data);
    s_motion.flags = 0;
    mark_received(attention->value->uint8 != 0, 0);
  }
}
static void DrawBitmap(bool (*screen)[LCD_WIDTH],
                       const uint8_t *bitmap,
                       uint8_t width,
                       uint8_t height,
                       uint8_t start_x,
                       uint8_t start_y)
{
    for (uint8_t y = 0; y < height; y++) {
        uint8_t row = bitmap[y];

        for (uint8_t x = 0; x < width; x++) {
            // Extract bit (MSB on the left)
            bool pixel = (row >> (width - 1 - x)) & 0x01;

            SetPixel(screen, start_x + x, start_y + y, pixel);
        }
    }
}

static void DrawBigDigit(bool (*screen)[LCD_WIDTH], int digit, uint8_t start_x, uint8_t start_y)
{
  switch (digit) {
    case 0: DrawBitmap(screen, big_0, 4, 7, start_x, start_y); break;
    case 1: DrawBitmap(screen, big_1, 4, 7, start_x, start_y); break;
    case 2: DrawBitmap(screen, big_2, 4, 7, start_x, start_y); break;
    case 3: DrawBitmap(screen, big_3, 4, 7, start_x, start_y); break;
    case 4: DrawBitmap(screen, big_4, 4, 7, start_x, start_y); break;
    case 5: DrawBitmap(screen, big_5, 4, 7, start_x, start_y); break;
    case 6: DrawBitmap(screen, big_6, 4, 7, start_x, start_y); break;
    case 7: DrawBitmap(screen, big_7, 4, 7, start_x, start_y); break;
    case 8: DrawBitmap(screen, big_8, 4, 7, start_x, start_y); break;
    case 9: DrawBitmap(screen, big_9, 4, 7, start_x, start_y); break;
    default: break;
  }
}

static void DrawSmallDigit(bool (*screen)[LCD_WIDTH], int digit, uint8_t start_x, uint8_t start_y)
{
  switch (digit) {
    case 0: DrawBitmap(screen, small_0, 3, 5, start_x, start_y); break;
    case 1: DrawBitmap(screen, small_1, 3, 5, start_x, start_y); break;
    case 2: DrawBitmap(screen, small_2, 3, 5, start_x, start_y); break;
    case 3: DrawBitmap(screen, small_3, 3, 5, start_x, start_y); break;
    case 4: DrawBitmap(screen, small_4, 3, 5, start_x, start_y); break;
    case 5: DrawBitmap(screen, small_5, 3, 5, start_x, start_y); break;
    case 6: DrawBitmap(screen, small_6, 3, 5, start_x, start_y); break;
    case 7: DrawBitmap(screen, small_7, 3, 5, start_x, start_y); break;
    case 8: DrawBitmap(screen, small_8, 3, 5, start_x, start_y); break;
    case 9: DrawBitmap(screen, small_9, 3, 5, start_x, start_y); break;
    default: break;
  }
}

static void DrawArrows(bool (*screen)[LCD_WIDTH], int seconds)
{
  int modSeconds = seconds%10;
  DrawBitmap(screen, (modSeconds > 0 && modSeconds < 6) ? arrow_full : arrow_empty, 3, 5, 17, 10);
  DrawBitmap(screen, (modSeconds > 1 && modSeconds < 7) ? arrow_full : arrow_empty, 3, 5, 20, 10);
  DrawBitmap(screen, (modSeconds > 2 && modSeconds < 8) ? arrow_full : arrow_empty, 3, 5, 23, 10);
  DrawBitmap(screen, (modSeconds > 3 && modSeconds < 9) ? arrow_full : arrow_empty, 3, 5, 26, 10);
  DrawBitmap(screen, (modSeconds > 4 && modSeconds < 10) ? arrow_full : arrow_empty, 3, 5, 29, 10);
}

static void update_time(bool (*screen)[LCD_WIDTH])
{
  // Get a tm structure
  time_t temp = time(NULL);
  struct tm *tick_time = localtime(&temp);

  // get correct hour for am or pm or 24h style
  int hour = 0;
  int minute = tick_time->tm_min;
  int second = tick_time->tm_sec;


  if (s_prev_minute >= 0 && minute != s_prev_minute) requestStateFromServer();
#ifdef HAS_STUDIO
  s_prev_minute = minute;
  refresh_status();
  return;
#endif
  // clear screen used for time
  ClearScreen(s_time_on_big_screen);

  // draw :
  SetPixel(screen, 12, 1, 1);
  SetPixel(screen, 12, 5, 1);

  if (clock_is_24h_style())
  {
    hour = tick_time->tm_hour;
  }
  else
  {
    hour = tick_time->tm_hour;
    if (hour >= 12)
    {
      // show pm
      DrawBitmap(screen, pm, 6, 8, 3, 8);
    }
    else
    {
      // show am
      DrawBitmap(screen, am, 6, 8, 3, 8);
    }

    if (hour == 0) hour = 12;
    if (hour >= 13)
    {
      hour -= 12;
    }
  }

  // handle first digit of the hour
  int hour1 = 0;
  if (hour >= 10)
  {
    hour1 = hour/10;
    DrawBigDigit(screen, hour1, 2, 0); // only draw first digit if there is one (no zero)
  }
  // 2nd digit of the hour
  DrawBigDigit(screen, hour - (hour1 * 10), 7, 0);
  // 1st digit minute
  int minute1 = 0;
  if (minute >= 10)
  {
    minute1 = minute/10;
  }
  DrawBigDigit(screen, minute1, 14, 0);
  // 2nd digit minute
  DrawBigDigit(screen, minute - (minute1 * 10), 19, 0);

  if (time_units == SECOND_UNIT)
  {
    // 1st digit second
    int second1 = 0;
    if (second >= 10)
    {
      second1 = second/10;
    }
    DrawSmallDigit(screen, second1, 25, 2);
    // 2nd digit second
    DrawSmallDigit(screen, second - (second1 * 10), 29, 2);

    // arrows
    DrawArrows(screen, second); // handle if drawing seconds
  }
  else
  {
    // show arrows instead of seconds to fill blank
    DrawBitmap(screen, arrow_empty, 3, 5, 25, 2);
    DrawBitmap(screen, arrow_empty_flip, 3, 5, 29, 2);


    // arrows
    if (minute % 2 == 0) // show empty arrows on even minutes
    {
      DrawArrows(screen, 0);
    }
    else // show full arrows on uneven minutes
    {
      DrawArrows(screen, 5);
    }
  }

  s_prev_minute = minute;

  // redraw time screen
  layer_mark_dirty(s_time_on_big_screen ? s_screen_layer : s_small_screen_layer);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
#ifdef HAS_STUDIO
  if (s_prefs.hourly && tick_time->tm_min==0 && s_prev_minute==59 &&
      dial_hour_signal(s_prefs,s_prev_minute,tick_time->tm_min,s_focused,quiet_time_is_active()))
    short_signal();
#endif
  update_time(s_time_on_big_screen ? s_screen_buffer : s_small_screen_buffer);
}

#ifdef HAS_STUDIO
#include "studio.h"
#include "original.h"

static void select_layout(void) {
  layer_set_hidden(s_dial, false);
  layer_set_hidden(bitmap_layer_get_layer(s_background_layer), s_studio);

  refresh_background();
}

static void area_changed(void *context) {
  layer_mark_dirty(s_dial);
}

static void dial_update(Layer *layer, GContext *ctx) {
  GRect view = layer_get_unobstructed_bounds(layer);
  time_t now = time(NULL);
  const struct tm current = *localtime(&now);
  // Use the compact clock if notifications reduce the safe display area.
  if (!s_studio && s_bitmap_bg && view.size.h == layer_get_bounds(layer).size.h) {
    original_draw(ctx, view, &current, pet_lcd());
    return;
  }
  studio_draw(ctx, view, &current, pet_lcd(), s_power, s_mode,
              !s_time_on_big_screen, time_units == SECOND_UNIT, s_configured,
              s_stale, s_showingAttentionIcon, s_motion.flags & MOTION_PAUSED, s_has_image);
}
#endif

static void main_window_load(Window *window) {
  // Get information about the Window
  Layer *window_layer = window_get_root_layer(window);

  // Create background layer
#if defined(PBL_PLATFORM_CHALK)
  s_background_layer = bitmap_layer_create(GRect(0, 0, 180, 180));
#elif defined(PBL_PLATFORM_GABBRO)
    s_background_layer = bitmap_layer_create(GRect(0, 0, 260, 260));
#elif defined(PBL_PLATFORM_EMERY)
    s_background_layer = bitmap_layer_create(GRect(0, 0, 200, 228));
#else
  s_background_layer = bitmap_layer_create(GRect(0, 0, 144, 168));
#endif
  bitmap_layer_set_compositing_mode(s_background_layer, GCompOpSet);

#ifndef HAS_STUDIO
  refresh_background();
#endif

  // Add it as a child layer to the Window's root layer
  layer_add_child(window_layer, bitmap_layer_get_layer(s_background_layer));

#ifndef HAS_STUDIO
  // Create bitmaps for icons
  s_bitmap_icon8 = gbitmap_create_with_resource(RESOURCE_ID_ICON8);

  // Create icons layer
#if defined(PBL_PLATFORM_CHALK)
  s_icons_layer = layer_create(GRect(0+18, 24+6, 144, 146));
#elif defined(PBL_PLATFORM_GABBRO)
  s_icons_layer = layer_create(GRect(0+45, 60, 180, 183));
#elif defined(PBL_PLATFORM_EMERY)
  s_icons_layer = layer_create(GRect(0+15, 44, 180, 183));
#else
  s_icons_layer = layer_create(GRect(0, 24, 144, 146));
#endif
  layer_set_update_proc(s_icons_layer, icons_update_proc);

  // Add to window
  layer_add_child(window_layer, s_icons_layer);

  // Create screen Layer
#if defined(PBL_PLATFORM_CHALK)
  s_screen_layer = layer_create(GRect(8+18, 51+6, 128, 64));
#elif defined(PBL_PLATFORM_GABBRO)
  s_screen_layer = layer_create(GRect(50, 92, 160, 80));
#elif defined(PBL_PLATFORM_EMERY)
  s_screen_layer = layer_create(GRect(20, 76, 160, 80));
#else
  s_screen_layer = layer_create(GRect(8, 51, 128, 64));
#endif
  layer_set_update_proc(s_screen_layer, screen_update_proc);

  // Add to window
  layer_add_child(window_layer, s_screen_layer);

  // Create small screen Layer
#if defined(PBL_PLATFORM_CHALK)
    s_small_screen_layer = layer_create(GRect(58, 14, 64, 32));
#elif defined(PBL_PLATFORM_GABBRO)
  s_small_screen_layer = layer_create(GRect(82, 32, 96, 48));
#elif defined(PBL_PLATFORM_EMERY)
  s_small_screen_layer = layer_create(GRect(52, 16, 96, 48));
#else
  s_small_screen_layer = layer_create(GRect(40, 8, 64, 32));
#endif
  layer_set_update_proc(s_small_screen_layer, small_screen_update_proc);

  // Add to window
  layer_add_child(window_layer, s_small_screen_layer);
#else
  s_dial = layer_create(layer_get_bounds(window_layer));
  layer_set_update_proc(s_dial, dial_update);
  layer_add_child(window_layer, s_dial);
  select_layout();
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers) {
    .did_change = area_changed
  }, NULL);
#endif

}

static void main_window_unload(Window *window) {
#ifdef HAS_STUDIO
  unobstructed_area_service_unsubscribe();
  layer_destroy(s_dial);
#endif
  bitmap_layer_destroy(s_background_layer);
  if (s_bitmap_bg) gbitmap_destroy(s_bitmap_bg);
#ifndef HAS_STUDIO
  if (s_bitmap_icon8) gbitmap_destroy(s_bitmap_icon8);
  layer_destroy(s_icons_layer);
  layer_destroy(s_screen_layer);
  layer_destroy(s_small_screen_layer);
#endif
}

static void requestStateFromServer(void) {
  if (!s_configured) return;
  DictionaryIterator *out;
  if (app_message_outbox_begin(&out) != APP_MSG_OK) return;
  // Version tag 0x6, positive even when transported through signed JS integers.
  // Read the OS snapshot only. No extra sample timer or radio round trip.
#if defined(PBL_PLATFORM_EMERY)
  const unsigned model = 1;
#elif defined(PBL_PLATFORM_GABBRO)
  const unsigned model = 2;
#elif defined(PBL_PLATFORM_FLINT)
  const unsigned model = 3;
#elif defined(PBL_PLATFORM_BASALT)
  const unsigned model = 4;
#elif defined(PBL_PLATFORM_DIORITE)
  const unsigned model = 5;
#elif defined(PBL_PLATFORM_CHALK)
  const unsigned model = 6;
#else
  const unsigned model = 7;
#endif
  BatteryChargeState p = battery_state_service_peek();
  uint32_t word = 0x60000000u | p.charge_percent | (p.is_charging << 7) |
    (p.is_plugged << 8) | ((s_mode & 3) << 9) | ((s_mode == AUTO) << 27) | ((time_units == SECOND_UNIT) << 11) |
    (model << 12) | (s_motion.count << 16) | (!s_time_on_big_screen << 24);
#ifdef HAS_STUDIO
  word |= s_studio << 25;
#endif
  dict_write_uint32(out, MESSAGE_KEY_RequestState, word);
  dict_write_uint16(out, MESSAGE_KEY_Draws, s_draws);
  dict_write_end(out);
  // A missed update expires locally. Never quit the clock on a failed send.
  if (app_message_outbox_send() == APP_MSG_OK) s_draws = 0;
}

static void init(void) {
  s_configured = persist_read_bool(CONFIGURED_KEY);
  s_stale = s_configured;
  s_showingAttentionIcon = persist_read_bool(ALERT_KEY);
  s_swap = persist_exists(TIME_ON_BIG_SCREEN_KEY) && !persist_read_bool(TIME_ON_BIG_SCREEN_KEY);
  s_time_on_big_screen = !s_configured || !s_swap;
  s_mode = supported_mode(persist_read_int(MOTION_MODE_KEY));
#ifdef HAS_STUDIO
  s_studio = persist_exists(STUDIO_KEY) ? persist_read_int(STUDIO_KEY) : 1;
  if (s_studio > 2) s_studio = 1;
  s_look = !persist_exists(LOOK_KEY) || persist_read_bool(LOOK_KEY);
#endif
#ifdef HAS_STUDIO
  s_prefs=dial_unpack((uint32_t)persist_read_int(DIAL_KEY));
  s_seconds_requested=persist_read_bool(USE_SECONDS_KEY);
  s_power=battery_state_service_peek();
  time_units=effective_tick();
  s_phone_connected=connection_service_peek_pebble_app_connection();
#else
  time_units = persist_read_bool(USE_SECONDS_KEY) ? SECOND_UNIT : MINUTE_UNIT;
#endif
  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load, .unload = main_window_unload
  });
  window_stack_push(s_main_window, true);
  app_message_register_inbox_received(prv_inbox_received_handler);
  if (app_message_open(640, 64) != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage unavailable");
  }
  battery_changed(battery_state_service_peek());
  battery_state_service_subscribe(battery_changed);
  app_focus_service_subscribe(focus_changed);
#ifdef HAS_STUDIO
  connection_service_subscribe((ConnectionHandlers){.pebble_app_connection_handler=phone_connection});
#endif
  refresh_clock();
  tick_timer_service_subscribe(time_units, tick_handler);
}

static void deinit(void) {
  suspend_playback();
  cancel_timer(&s_expiry);
  s_focused = false;
#ifdef HAS_STUDIO
  connection_service_unsubscribe();
  cancel_timer(&s_lost_timer);
#endif
#ifdef HAS_STUDIO
  cancel_timer(&s_detail_timer);
#endif
  update_listening();
  app_focus_service_unsubscribe();
  battery_state_service_unsubscribe();
  tick_timer_service_unsubscribe();
  app_message_deregister_callbacks();
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
