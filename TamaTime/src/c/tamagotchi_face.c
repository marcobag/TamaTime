#include <pebble.h>
#include "motion.h"
#include "replay.h"

#define MEM_BUFFER_SIZE 464
#define LCD_WIDTH 32
#define LCD_HEIGHT 16
#define VRAM_SIZE 77
#define BYTES_PER_LINE 32
#define BITS_PER_BYTE 8
// Keep the other persisted keys stable. The old footer preference (32)
// must not turn on the new seconds column before the phone reconnects.
enum { TIME_ON_BIG_SCREEN_KEY = 33, CONFIGURED_KEY, MOTION_MODE_KEY, ALERT_KEY, STUDIO_KEY, LOOK_KEY, DIAL_KEY, USE_SECONDS_KEY };
enum { ON_GESTURE, ALWAYS, STILL, ON_LIGHT, AUTO };
enum { GLANCE_MS = 4000, EXPIRE_MS = 125000 };

static Window *s_main_window;
static Layer *s_dial;
static bool s_has_image;
static TimeUnits time_units;
static bool s_showingAttentionIcon, s_configured, s_swap;
static bool s_time_on_big_screen = true;
static bool s_screen_buffer[LCD_HEIGHT][LCD_WIDTH];
static Motion s_motion;
static Replay s_replay;
// Only an actual, validated walk sets this timestamp. Never persist poses.
static time_t s_walk_at;
static bool s_bridging;
static AppTimer *s_step_timer, *s_expiry;
static AppTimer *s_first_second;
static uint8_t s_recovery_left;
static uint8_t s_mode, s_index;
static uint16_t s_glance_ms;
static bool s_stale, s_low, s_listening;
static bool s_focused = true;
static time_t s_last_gesture;
static int s_prev_minute = -1;
static uint16_t s_draws;
static BatteryChargeState s_power;
#include "dial_prefs.h"
static DialPrefs s_prefs;
static bool s_seconds_requested;
static AppTimer *s_detail_timer;
static uint8_t s_detail[13];
static time_t s_last_look;
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define HAS_STUDIO
#include "world_motion.h"
#include "sleep_lcd.h"
#include "agenda.h"
static uint8_t s_sleep_pose;
static WorldMotion s_world;
static BitmapLayer *s_background_layer;
static GBitmap *s_bitmap_bg;
static bool s_phone_connected;
static AppTimer *s_lost_timer;
static time_t s_last_short_vibe;
static uint8_t s_studio;
static bool s_look;
static uint8_t s_weather[6];
static uint8_t s_temperature;
static unsigned prepare_reading(void);
static void reset_titles(void);
static bool s_deferred_glance;
static time_t s_celebrate, s_sky_at;
static bool s_was_alive;
static void select_layout(void);
#endif
#if defined(HAS_STUDIO) || defined(PBL_PLATFORM_FLINT) || defined(TEST_BACKLIGHT)
#define HAS_LIGHT
static bool s_listening_light;
#endif
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
// Session only. Never write a timestamp to flash on the minute tick.
static time_t s_last_sync;
static time_t s_last_request;
static bool s_reconnect_pending;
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
  layer_mark_dirty(s_dial);
}

static void requestStateFromServer(void);
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
// At most one catch-up per actual return of the phone connection. Never
// wake a hidden dial, duplicate a recent tick, or poll in the background.
static void recover_link(void) {
  if (!s_reconnect_pending || !s_focused) return;
  s_reconnect_pending=false;
  if (!s_stale || !s_configured) return;
  time_t now=time(NULL);
  if ((s_last_request && now>=s_last_request && now-s_last_request<15) ||
      localtime(&now)->tm_sec>=55) return;
  requestStateFromServer();
}
#endif
static void refresh_clock(void);
static void tick_handler(struct tm *tick_time, TimeUnits units_changed);
static void recover_seconds(void *data);

// Every platform now draws the clock directly. Changing the pet size never
// copies or overwrites the LCD and only one 32x16 framebuffer is needed.
static bool (*pet_lcd(void))[LCD_WIDTH] {
  return s_screen_buffer;
}

static void refresh_pet(void) {
  layer_mark_dirty(s_dial);
}

static void cancel_timer(AppTimer **timer) {
  if (*timer) app_timer_cancel(*timer);
  *timer = NULL;
}

#include "sitter.h"

static bool bridge_expired(void) {
  if (!s_bridging) return false;
  time_t now=time(NULL);
  if (now>=s_walk_at && now-s_walk_at<150 && sitter_active()) return false;
  s_motion.count=0;
  s_index=0;
  s_bridging=false;
  return true;
}

static TimeUnits effective_tick(void) {
  return dial_seconds(s_prefs, s_seconds_requested, s_power.charge_percent,
                      s_power.is_charging || s_power.is_plugged) ? SECOND_UNIT : MINUTE_UNIT;
}

static void update_tick(void) {
  TimeUnits next=effective_tick();
  if (next==time_units) return;
  cancel_timer(&s_first_second);
  time_units=next;
  tick_timer_service_subscribe(next,tick_handler);
  if (next==SECOND_UNIT && s_focused) {
    // A wall-clock correction concurrent with this switch can leave the
    // watch on minute delivery until the next boundary. Normally the first
    // real second cancels this one-shot before it ever wakes the watch.
    s_recovery_left=60;
    s_first_second=app_timer_register(1250,recover_seconds,NULL);
  }
}

#ifdef HAS_STUDIO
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
  s_reconnect_pending=connected;
  if (connected) recover_link();
  cancel_timer(&s_lost_timer);
  if (!connected && s_prefs.disconnect_vibe && s_focused)
    s_lost_timer=app_timer_register(15000,report_lost,NULL);
  if (s_prefs.disconnect==1) refresh_status();
}

#endif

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
#ifdef HAS_STUDIO
  if (!s_prefs.disconnect_vibe) cancel_timer(&s_lost_timer);
#endif
  if ((uint32_t)persist_read_int(DIAL_KEY)!=bits) persist_write_int(DIAL_KEY,(int)bits);
}

#ifdef HAS_STUDIO
static void refresh_background(void) {
  // Only allocate the plate for Originale. The two sizes share their layout
  // across connected and offline states. Never reload on an ordinary sync.
  static uint32_t loaded;
  uint32_t resource = s_studio ? 0 : s_swap ? RESOURCE_ID_BG_IMAGE_SCREEN : RESOURCE_ID_BG_IMAGE;
  if (loaded == resource && (s_bitmap_bg || !resource)) return;
  loaded = resource;
  bitmap_layer_set_bitmap(s_background_layer, NULL);
  if (s_bitmap_bg) gbitmap_destroy(s_bitmap_bg);
  s_bitmap_bg = NULL;
  if (s_studio) return;
  s_bitmap_bg = gbitmap_create_with_resource(resource);
  bitmap_layer_set_bitmap(s_background_layer, s_bitmap_bg);
}
#endif

static void schedule_step(void);
static void suspend_playback(void);
static void update_listening(void);

#ifdef HAS_STUDIO
static bool sleep_enabled(void) {
  return s_sleep_pose && s_studio==2 && s_configured && s_focused && !s_stale &&
    s_mode!=STILL && (s_power.charge_percent>20 || s_power.is_charging || s_power.is_plugged);
}

static bool sleep_playing(void) {
  return !s_replay.running && !s_detail_timer && sleep_enabled() && (!glancing() || s_glance_ms);
}

static void sleep_timeout(void *data);

// Reuse the pose timer only if there is no seconds tick. A sleeping LCD
// never has a playable walk, so the two cannot contend for the timer.
static void sync_sleep_timer(void) {
  if (!s_sleep_pose) return;
  if (!sleep_enabled()) s_glance_ms=0;
  unsigned ms=sleep_interval(time_units==SECOND_UNIT,glancing(),s_power.is_charging||s_power.is_plugged);
  if (!ms || !sleep_playing()) cancel_timer(&s_step_timer);
  else if (!s_step_timer) s_step_timer=app_timer_register(ms,sleep_timeout,NULL);
}

static void step_sleep(void) {
  if (!sleep_playing()) return;
  if (glancing()) s_glance_ms=s_glance_ms>1000 ? s_glance_ms-1000 : 0;
  s_sleep_pose=3-s_sleep_pose;
  sleep_paint(pet_lcd(),s_sleep_pose);
  s_world.phase+=2;
  // The server's walk-step counter intentionally excludes local sleep poses.
}

static void sleep_timeout(void *data) {
  s_step_timer=NULL;
  if (!sleep_playing() || time_units==SECOND_UNIT) return;
  step_sleep();
  sync_sleep_timer();
  refresh_pet();
}
#endif

static bool playable(void) {
#ifdef HAS_STUDIO
  if (sleep_enabled()) return true;
#endif
  return s_motion.count!=0 && !bridge_expired();
}

static void recover_seconds(void *data) {
  (void)data;
  s_first_second=NULL;
  if (time_units!=SECOND_UNIT || !s_focused) return;
  // Only bridge the missing display updates, for at most a minute. Do not
  // synthesize clock events, requests, pet steps or hourly signals.
#ifdef HAS_STUDIO
  if (sleep_playing()) step_sleep();
#endif
  refresh_status();
  if (--s_recovery_left)
    s_first_second=app_timer_register(1000,recover_seconds,NULL);
}

static bool replay_pending(void) {
  time_t now=time(NULL);
  return s_replay.size && !s_replay.seen && s_configured && !s_stale && !s_low &&
    s_mode!=STILL && now>=s_replay.received && now-s_replay.received<REPLAY_KEEP;
}

static void exit_replay(void) {
  cancel_timer(&s_step_timer);
  if (s_replay.manual) s_replay.seen=true;
  s_replay.running=false;
  s_index=0;
  if (glancing() && s_replay.manual) s_glance_ms=GLANCE_MS;
  schedule_step();
  update_listening();
  refresh_pet();
}

static void replay_advance(void *data) {
  (void)data;
  s_step_timer=NULL;
  if (s_focused && s_replay.running && replay_pending()) {
    unsigned hold=replay_decode(&s_replay,pet_lcd());
    if (hold) {
      if (s_draws<UINT16_MAX) ++s_draws;
      refresh_pet();
      s_step_timer=app_timer_register(hold,replay_advance,NULL);
      if (s_step_timer) return;
    }
  }
  exit_replay();
}

static bool play_replay(bool manual) {
  if (!s_focused || s_detail_timer || s_replay.running || !replay_pending()) return false;
  suspend_playback();
  s_replay.running=true;
#ifdef HAS_STUDIO
  sync_sleep_timer();
#endif
  s_replay.manual=manual;
  s_replay.started=time(NULL);
  s_replay.offered=true;
  s_replay.offset=REPLAY_HEADER;
  memset(s_replay.lcd,0,sizeof(s_replay.lcd));
  replay_advance(NULL);
  return true;
}

static void advance(void *data) {
  s_step_timer = NULL;
  if (bridge_expired()) {
    update_listening();
    return;
  }
  if (!s_motion.count || s_stale || !s_focused || s_mode == STILL) return;
  if (glancing() && (!s_glance_ms || s_low)) return;
#ifdef HAS_STUDIO
  // Background activity follows actual pet playback, never clock seconds.
  world_advance(&s_world,s_studio==2,
      (s_detail[0] && (s_detail[5]&0xE9)) || (s_motion.flags&MOTION_PAUSED),
      s_power.charge_percent,s_power.is_charging || s_power.is_plugged);
#endif
  if (s_draws < UINT16_MAX) ++s_draws;
  if (++s_index >= s_motion.count) s_index = 0;
  schedule_step();
  refresh_pet();
}

// Each timer belongs to the current pose. No timer runs at rest.
static void schedule_step(void) {
  if (s_replay.running) return;
  cancel_timer(&s_step_timer);
  if (bridge_expired()) return;
#ifdef HAS_STUDIO
  if (s_sleep_pose && s_studio==2) {
    memset(pet_lcd(),0,sizeof(s_screen_buffer));
    sleep_paint(pet_lcd(),s_sleep_pose);
    sync_sleep_timer();
    return;
  }
#endif
  uint16_t hold = motion_frame(&s_motion, s_index, pet_lcd());
  if (!hold || s_detail_timer || !s_focused || s_stale || s_mode == STILL) return;
  if (glancing()) {
    if (s_low || s_glance_ms <= hold) {
      s_glance_ms = 0;
      return;
    }
    s_glance_ms -= hold;
  }
#ifdef HAS_STUDIO
  s_world.hold_ms=hold;
#endif
  s_step_timer = app_timer_register(hold, advance, NULL);
}

static void glance(void) {
  if (s_detail_timer) return;
  if (bridge_expired()) update_listening();
  if (!playable() || s_stale || !s_focused || s_low || s_step_timer) return;
  time_t now = time(NULL);
  if (now >= s_last_gesture && now - s_last_gesture < 8) return;
  s_last_gesture = now;
#ifdef HAS_STUDIO
  if (s_sleep_pose) {
    s_glance_ms=GLANCE_MS;
    step_sleep();
    sync_sleep_timer();
    refresh_pet();
    return;
  }
#endif
  s_glance_ms = automatic_on_battery() && s_power.charge_percent > 20 ? 12000 : GLANCE_MS;
  advance(NULL);
}

#ifdef HAS_STUDIO
static void close_details(void *data) {
  (void)data;
  s_detail_timer=NULL;
  reset_titles();
  bool play=s_deferred_glance;
  s_deferred_glance=false;
  if (s_focused && s_configured && !s_stale) {
    if (!glancing() && !s_replay.offered && play_replay(false)) return;
    if (!glancing() && s_mode!=STILL) schedule_step();
    else if (play) glance();
    update_listening();
  }
  refresh_status();
}

static bool can_peek(void) {
  return s_look && s_configured && s_focused && !s_stale && s_detail[0] &&
    !(s_detail[5] & 0xE0) && s_detail[1] <= 4 && s_detail[2] <= 4;
}

static bool agenda_peek(void) {
  if (!s_look || !s_configured || !s_focused || !s_studio || !s_day.count) return false;
  time_t now=time(NULL);
  DayPlan plan=agenda_today(localtime(&now));
  return plan.now || plan.next;
}
#endif

static void gesture(AccelAxisType axis, int32_t direction) {
  bool peek = false;
#ifdef HAS_STUDIO
  peek |= can_peek() || agenda_peek();
  if (s_detail_timer) {
    // Ignore sensor bounce. A second deliberate gesture exits long titles.
    time_t at=time(NULL);
    if (at>=s_last_look && at-s_last_look>=2) {
      cancel_timer(&s_detail_timer);
      close_details(NULL);
    }
    return;
  }
#endif
  if (s_replay.running) {
    if (!s_replay.manual) {
      suspend_playback();
      play_replay(true);
    } else {
      time_t now=time(NULL);
      if (now<s_replay.started || now-s_replay.started>=2) exit_replay();
    }
    return;
  }
  if (play_replay(true)) return;
  time_t now = time(NULL);
  if (peek && !s_detail_timer && (now < s_last_look || now - s_last_look >= 8) &&
      (now < s_last_gesture || now - s_last_gesture >= 2)) {
    s_last_look = now;
#ifdef HAS_STUDIO
    unsigned hold=prepare_reading();
    s_detail_timer=app_timer_register(hold,close_details,NULL);
    if (s_detail_timer) {
      s_deferred_glance=s_mode==ON_GESTURE || automatic_on_battery();
      suspend_playback();
      refresh_status();
      return;
    }
#endif
  }
  if (s_mode == ON_GESTURE || automatic_on_battery()) glance();
}

#ifdef HAS_LIGHT
static void light_changed(bool on) {
#ifdef HAS_STUDIO
  if (on && s_detail_timer && s_mode==ON_LIGHT) {
    s_deferred_glance=true;
    return;
  }
#endif
  if (on && glancing() && !s_replay.offered && play_replay(false)) return;
  if (on && (s_mode == ON_LIGHT || (automatic_on_battery() && s_power.charge_percent > 20))) glance();
}
#endif

static void update_listening(void) {
  bool ready = playable() && !s_stale && s_focused && !s_low;
  bool tap = (s_focused && replay_pending()) || (ready && (s_mode == ON_GESTURE || automatic_on_battery()));
#ifdef HAS_STUDIO
  sync_sleep_timer();
  tap |= can_peek() || agenda_peek();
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
  if (s_replay.running) {
    s_replay.running=false;
    motion_frame(&s_motion,s_index,pet_lcd());
  }
  cancel_timer(&s_step_timer);
  s_glance_ms = 0;
}

static void focus_changed(bool focused) {
  s_focused = focused;
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
  if (focused) recover_link();
#endif
#ifdef HAS_STUDIO
  reset_titles();
  if (!focused) cancel_timer(&s_lost_timer);
  else refresh_status();
#endif
  if (!focused) {
    cancel_timer(&s_detail_timer);
    cancel_timer(&s_first_second);
    suspend_playback();
  }
  else if (!s_replay.offered && !glancing() && play_replay(false)) update_listening();
  else if ((s_mode == ALWAYS || (s_mode == AUTO && !automatic_on_battery())) && s_motion.count && !s_stale) schedule_step();
  update_listening();
}

static void battery_changed(BatteryChargeState battery) {
  bool continuous = s_mode == AUTO && !automatic_on_battery();
  s_power = battery;
  update_tick();
  refresh_status();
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
  cancel_timer(&s_detail_timer);
  sitter_clear();
  s_stale = true;
  suspend_playback();
  update_listening();
  refresh_status();
}

static void mark_received(bool attention, uint8_t flags) {
  s_has_image = true;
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

#ifdef HAS_STUDIO
static void accept_sky(DictionaryIterator *iter) {
  Tuple *weather = dict_find(iter, MESSAGE_KEY_WeatherData);
  if (weather && weather->type == TUPLE_BYTE_ARRAY &&
      (weather->length==sizeof(s_weather) || weather->length==sizeof(s_weather)+1)) {
    uint8_t raw[sizeof(s_weather)+1]={0};
    memcpy(raw,weather->value->data,weather->length);
    memcpy(s_weather,raw,sizeof(s_weather));
    s_temperature=raw[sizeof(s_weather)];
    s_sky_at = time(NULL);
  }
}

static bool sky_temperature(int *degrees) {
  time_t now=time(NULL);
  if (!s_temperature || !s_sky_at || now<s_sky_at || now-s_sky_at>=125) return false;
  *degrees=(int)s_temperature-100;
  return true;
}
#endif

static void accept_motion(const uint8_t *bytes, uint16_t len, DictionaryIterator *iter) {
  bool moving = s_motion.count && !s_stale;
  uint8_t profile = s_motion.profile, stage = s_motion.stage;
  Tuple *detail = dict_find(iter, MESSAGE_KEY_ContextData);
  const uint8_t *c=detail && detail->type==TUPLE_BYTE_ARRAY &&
    (detail->length==SITTER_CONTEXT || detail->length==SITTER_RECEIPT) &&
    detail->value->uint8==1 ? detail->value->data : NULL;
  time_t now=time(NULL);
  // During a care the server temporarily drops its walk, sometimes in
  // the middle of drawing an empty LCD. Only bridge an exact v1 still
  // for the same healthy, awake pet. Never mask a new stage or a pause.
  bool care_still=len==70 && bytes[0]==1 && !(bytes[1]&~MOTION_ATTENTION) &&
    !bytes[68] && !bytes[69] && bytes[2] && bytes[3] && bytes[3]<=11 &&
    c && sitter_minutes(c,bytes[1]) && !(c[5]&3) && c[1]<=4 && c[2]<=4;
  bool transient=care_still && bytes[2]==profile && bytes[3]==stage && !s_stale && s_has_image &&
    s_detail[0] && !(s_detail[5]&0xeb) && !(s_motion.flags&(MOTION_STALE|MOTION_PAUSED));
  bool keep=transient && moving && now>=s_walk_at && now-s_walk_at<150;
  bool blank=care_still && !keep;
  for (int i=4; blank && i<68; ++i) if (bytes[i]) blank=false;
  if (keep || (transient && blank)) {
    // Keep the pose timer and remaining glance budget exactly as they are.
    // Past the hard limit a blank can keep only a stationary image.
    s_motion.flags=s_motion.data[1]=bytes[1];
    if (!keep) {
      s_motion.count=s_index=0;
      suspend_playback();
    }
  } else {
    if (!motion_parse(&s_motion, bytes, len)) return;
    if (s_motion.count) s_walk_at=now;
  }
  s_bridging=keep;
  memset(s_detail, 0, sizeof(s_detail));
  if (c) {
    memcpy(s_detail,c,sizeof(s_detail));
    s_sitter=(Sitter){now,sitter_minutes(c,s_motion.flags)};
  } else sitter_clear();
  if ((!s_detail[0] || (s_detail[5] & 0xE8) || (s_motion.flags & (MOTION_STALE | MOTION_PAUSED)))
#ifdef HAS_STUDIO
      && !agenda_peek()
#endif
     )
    cancel_timer(&s_detail_timer);
#ifdef HAS_STUDIO
  memset(s_weather, 0, sizeof(s_weather));
  s_sky_at = 0;
  accept_sky(iter);
  uint8_t night=sleep_pose(&s_motion,s_detail);
  bool keep_sleep=night && s_sleep_pose && profile==s_motion.profile && stage==s_motion.stage &&
                  !s_stale && s_studio==2 && s_mode!=STILL;
  if (!keep_sleep) s_sleep_pose=night;
  bool alive = s_detail[0] && !(s_detail[5] & 0xE8) && !(s_motion.flags & (MOTION_STALE | MOTION_PAUSED));
  if (s_was_alive && alive && profile == s_motion.profile && stage != s_motion.stage &&
      ((stage == 1 && s_motion.stage == 2) ||
       (stage == 2 && (s_motion.stage == 3 || s_motion.stage == 4)) ||
       ((stage == 3 || stage == 4) && s_motion.stage >= 5 && s_motion.stage <= 10) ||
       (stage == 7 && s_motion.stage == 11))) s_celebrate = time(NULL);
  if (!alive || profile != s_motion.profile) s_celebrate = 0;
  s_was_alive = alive;
#endif
  if (s_replay.size && ((s_motion.flags & (MOTION_STALE | MOTION_PAUSED)) ||
      s_motion.profile!=s_replay.profile || s_motion.stage!=s_replay.stage ||
      (s_detail[0] && (s_detail[5]&0xE8)))) {
    if (s_replay.running) suspend_playback();
    s_replay.size=0;
  }
  if (s_replay.running || keep || (transient && blank)) {
    mark_received((s_motion.flags & MOTION_ATTENTION)!=0,s_motion.flags);
    return;
  }
  bool same = moving && s_motion.count && profile == s_motion.profile && stage == s_motion.stage;
  int match = same && s_mode != STILL ? motion_match(&s_motion, pet_lcd()) : -1;
  if (!same) {
#ifdef HAS_STUDIO
    if (!keep_sleep)
#endif
      suspend_playback();
  }
  s_index = match < 0 ? 0 : (uint8_t)match;
  mark_received((s_motion.flags & MOTION_ATTENTION) != 0, s_motion.flags);
  // A new session cannot borrow a pet from the old session. Show the
  // waiting state instead of claiming a completely blank image is ready.
  if (blank) s_has_image=false;
#ifdef HAS_STUDIO
  if (keep_sleep) return;
#endif
  schedule_step();
  if (match < 0) refresh_pet();
}

static void save_flag(int key, bool value) {
  if (!persist_exists(key) || persist_read_bool(key) != value) persist_write_bool(key, value);
}

static void configure(DictionaryIterator *iter, bool configured) {
  uint8_t previous_mode=s_mode;
  bool was_reading=s_detail_timer!=NULL;
  Tuple *seconds = dict_find(iter, MESSAGE_KEY_UseSeconds);
  Tuple *swap = dict_find(iter, MESSAGE_KEY_SwapScreens);
  Tuple *mode = dict_find(iter, MESSAGE_KEY_MotionMode);
  apply_preferences(iter);
  if (seconds && seconds->length) {
    s_seconds_requested=seconds->value->uint8!=0;
    save_flag(USE_SECONDS_KEY,s_seconds_requested);
  }
  update_tick();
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
    if (!s_look || style!=s_studio) cancel_timer(&s_detail_timer);
    if (style != s_studio) {
      s_studio = style;
      persist_write_int(STUDIO_KEY, style);
      select_layout();
      if (s_sleep_pose) schedule_step();
    }
  }
  refresh_background();
  if (configured && s_studio==2) accept_sky(iter);
#endif
  if (mode && mode->length && mode->value->uint8 <= AUTO &&
      s_mode != supported_mode(mode->value->uint8)) {
    s_mode = supported_mode(mode->value->uint8);
    s_draws = 0;
    persist_write_int(MOTION_MODE_KEY, s_mode);
    suspend_playback();
  }
  if (!configured) {
    memset(&s_replay,0,sizeof(s_replay));
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
    s_last_sync = 0;
    s_last_request = 0;
    s_reconnect_pending=false;
#endif
    s_has_image = false;
    cancel_timer(&s_detail_timer);
    sitter_clear();
    s_bridging=false;
    s_walk_at=0;
    s_detail[0] = 0;
#ifdef HAS_STUDIO
    s_was_alive = false;
    s_celebrate = 0;
    s_world=(WorldMotion){0};
    s_sleep_pose=0;
    s_sky_at = 0;
    agenda_clear();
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
    s_stale = configured;
  }
  s_time_on_big_screen = !configured || !s_swap;
  // A scene or colour change must not restart a pose or shorten a glance.
#ifdef HAS_STUDIO
  reset_titles();
  if (previous_mode!=s_mode) s_deferred_glance=false;
#endif
  if (s_motion.count && (previous_mode!=s_mode || (was_reading && !s_detail_timer))) {
    if (s_mode == STILL) s_index = 0;
    schedule_step();
  }
  update_listening();
  refresh_clock();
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

          s_screen_buffer[y][x] = bit;
        }
    }

    refresh_pet();

    #undef COPY_RANGE
    #undef COPY_RANGE_REVERSE
}

static void prv_inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *configured = dict_find(iter, MESSAGE_KEY_Configured);
  if (configured && configured->length) configure(iter, configured->value->uint8 != 0);
  if (!s_configured) return;
#ifdef HAS_STUDIO
  Tuple *agenda=dict_find(iter,MESSAGE_KEY_AgendaData);
  if (!s_studio) agenda_clear();
  else if (agenda) {
    if (agenda->type!=TUPLE_BYTE_ARRAY || agenda->length!=2 || agenda->value->uint8!=2)
      reset_titles();
    if (agenda->type==TUPLE_BYTE_ARRAY) agenda_read(agenda->value->data,agenda->length,time(NULL));
    else agenda_clear();
    update_listening();
    refresh_status();
  }
#endif
  Tuple *packet = dict_find(iter, MESSAGE_KEY_MotionData);
  if (packet && packet->type == TUPLE_BYTE_ARRAY) {
    accept_motion(packet->value->data, packet->length, iter);
    Tuple *replay=dict_find(iter,MESSAGE_KEY_ReplayData);
    if (replay && replay->type==TUPLE_BYTE_ARRAY && replay_valid(replay->value->data,replay->length) &&
        !s_stale && !(s_motion.flags&MOTION_PAUSED) && s_motion.profile &&
        !(s_detail[0] && (s_detail[5]&0xE8))) {
      const uint8_t *bytes=replay->value->data;
      uint32_t id=replay_id(bytes);
      if (id!=s_replay.id) {
        if (s_replay.running) suspend_playback();
        s_replay=(Replay){.id=id,.received=time(NULL),.size=replay->length,
                          .profile=s_motion.profile,.stage=s_motion.stage};
        memcpy(s_replay.bytes,bytes,replay->length);
        if (!glancing()) play_replay(false);
        update_listening();
        refresh_status();
      }
    }
    return;
  }
  // Old Beeplet servers have no motion header. Preserve their original LCD.
  Tuple *ram = dict_find(iter, MESSAGE_KEY_STATEmemory);
  Tuple *attention = dict_find(iter, MESSAGE_KEY_STATEshowing_attention_icon);
  if (ram && ram->type == TUPLE_BYTE_ARRAY && ram->length == MEM_BUFFER_SIZE &&
      attention && attention->length) {
    suspend_playback();
    memset(&s_replay,0,sizeof(s_replay));
    s_motion.count = 0;
    s_bridging=false;
    cancel_timer(&s_detail_timer);
    sitter_clear();
    s_detail[0] = 0;
#ifdef HAS_STUDIO
    s_was_alive = false;
    s_sleep_pose=0;
#endif
    set_screen_to_last_state(ram->value->data);
    s_motion.flags = 0;
    mark_received(attention->value->uint8 != 0, 0);
  }
}

static void refresh_clock(void) {
  time_t now = time(NULL);
  int minute = localtime(&now)->tm_min;
  if (s_prev_minute >= 0 && minute != s_prev_minute) {
    if (bridge_expired()) update_listening();
    requestStateFromServer();
  }
  if (minute!=s_prev_minute && s_replay.size && !s_replay.running &&
      (now<s_replay.received || now-s_replay.received>=REPLAY_KEEP)) {
    s_replay.size=0;
    update_listening();
  }
  s_prev_minute = minute;
  refresh_status();
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  if (s_first_second && (units_changed&SECOND_UNIT)) cancel_timer(&s_first_second);
#ifdef HAS_STUDIO
  if (time_units==SECOND_UNIT) step_sleep();
  if (s_prefs.hourly && tick_time->tm_min==0 && s_prev_minute==59 &&
      dial_hour_signal(s_prefs,s_prev_minute,tick_time->tm_min,s_focused,quiet_time_is_active()))
    short_signal();
#endif
  refresh_clock();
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
  GRect bounds = layer_get_bounds(layer);
  if (!s_studio || !s_day.count || !agenda_valid(now) ||
      view.size.w!=bounds.size.w || view.size.h!=bounds.size.h) reset_titles();
  // Use the compact clock if notifications reduce the safe display area.
  if (!s_studio && s_bitmap_bg && view.size.h == bounds.size.h && view.size.w == bounds.size.w) {
    original_draw(ctx, view, &current, pet_lcd());
    return;
  }
  studio_draw(ctx, view, &current, pet_lcd(), s_power, s_mode,
              !s_time_on_big_screen, time_units == SECOND_UNIT, s_configured,
              s_stale || (s_detail[0] && (s_detail[5]&128)), s_showingAttentionIcon, s_motion.flags & MOTION_PAUSED, s_has_image);
}
#else
#include "compact.h"
#endif

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
#ifdef HAS_STUDIO
#if defined(PBL_PLATFORM_GABBRO)
  s_background_layer = bitmap_layer_create(GRect(0, 0, 260, 260));
#else
  s_background_layer = bitmap_layer_create(GRect(0, 0, 200, 228));
#endif
  bitmap_layer_set_compositing_mode(s_background_layer, GCompOpSet);
  layer_add_child(window_layer, bitmap_layer_get_layer(s_background_layer));
#endif
  s_dial = layer_create(layer_get_bounds(window_layer));
#ifdef HAS_STUDIO
  layer_set_update_proc(s_dial, dial_update);
#else
  layer_set_update_proc(s_dial, compact_update);
#endif
  layer_add_child(window_layer, s_dial);
#ifdef HAS_STUDIO
  select_layout();
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers) {
    .did_change = area_changed
  }, NULL);
#endif
}

static void main_window_unload(Window *window) {
#ifdef HAS_STUDIO
  unobstructed_area_service_unsubscribe();
  bitmap_layer_destroy(s_background_layer);
  if (s_bitmap_bg) gbitmap_destroy(s_bitmap_bg);
#endif
  layer_destroy(s_dial);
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
#ifdef HAS_STUDIO
  if (s_day.count && !agenda_valid(time(NULL))) agenda_clear();
  if (s_day.count) dict_write_uint16(out,MESSAGE_KEY_AgendaData,1);
#endif
  dict_write_end(out);
  // A missed update expires locally. Never quit the clock on a failed send.
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_draws = 0;
#if defined(HAS_STUDIO) || defined(TEST_BACKLIGHT)
    s_last_request=time(NULL);
#endif
  }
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
  s_prefs=dial_unpack((uint32_t)persist_read_int(DIAL_KEY));
  s_seconds_requested=persist_read_bool(USE_SECONDS_KEY);
  s_power=battery_state_service_peek();
  time_units=effective_tick();
#ifdef HAS_STUDIO
  s_phone_connected=connection_service_peek_pebble_app_connection();
#endif
  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load, .unload = main_window_unload
  });
  window_stack_push(s_main_window, true);
  app_message_register_inbox_received(prv_inbox_received_handler);
#ifdef HAS_STUDIO
  // Maximum 710 bytes with three long UTF-8 titles and a full clip.
  const unsigned inbox=768;
#else
  enum { inbox=640 };
#endif
  if (app_message_open(inbox, 64) != APP_MSG_OK) {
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
  cancel_timer(&s_first_second);
  cancel_timer(&s_expiry);
  s_focused = false;
#ifdef HAS_STUDIO
  reset_titles();
  connection_service_unsubscribe();
  cancel_timer(&s_lost_timer);
#endif
  cancel_timer(&s_detail_timer);
  sitter_clear();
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
