#ifndef TEST_PEBBLE_H
#define TEST_PEBBLE_H

// Host-only stand-ins for the playback test. No Pebble SDK or radio required.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

typedef int Window, Layer, GBitmap, BitmapLayer, GContext, TimeUnits, AccelAxisType;
typedef struct { uint8_t charge_percent; bool is_charging, is_plugged; } BatteryChargeState;
#define TEST_BACKLIGHT 1
enum { MINUTE_UNIT, SECOND_UNIT, APP_MSG_OK, TUPLE_BYTE_ARRAY, TUPLE_INT, TUPLE_UINT,
       RESOURCE_ID_BG_IMAGE_BW_SCREEN, RESOURCE_ID_BG_IMAGE_BW, RESOURCE_ID_ICON8 };
enum { MESSAGE_KEY_JSReady, MESSAGE_KEY_Configured, MESSAGE_KEY_MotionData,
       MESSAGE_KEY_STATEmemory, MESSAGE_KEY_STATEshowing_attention_icon,
       MESSAGE_KEY_UseSeconds, MESSAGE_KEY_SwapScreens, MESSAGE_KEY_MotionMode,
       MESSAGE_KEY_RequestState, MESSAGE_KEY_Draws, MESSAGE_KEY_DialPrefs,
       MESSAGE_KEY_ContextData, MESSAGE_KEY_ReplayData, KEY_COUNT };

// Timers are one-shot. Callbacks run at their deadline and can re-arm themselves.
typedef struct { unsigned due; void (*callback)(void *); void *data; } AppTimer;
enum { TIMER_SLOTS = 5 }; // motion, state expiry, care notice, wrist peek and first second
static AppTimer timers[TIMER_SLOTS];
static unsigned now_ms = 86400000;
#define time(ptr) ((time_t)(now_ms / 1000))
#define localtime gmtime
static AppTimer *app_timer_register(unsigned delay, void (*callback)(void *), void *data) {
  assert(delay > 0);
  for (int i = 0; i < TIMER_SLOTS; ++i) {
    if (timers[i].callback) continue;
    timers[i] = (AppTimer){now_ms + delay, callback, data};
    return &timers[i];
  }
  assert(!"unexpected overlapping timers");
  return NULL;
}
static void app_timer_cancel(AppTimer *timer) {
  assert(timer && timer->callback);
  timer->callback = NULL;
}
static void elapse(unsigned delay) {
  unsigned end = now_ms + delay;
  for (;;) {
    AppTimer *next = NULL;
    for (int i = 0; i < TIMER_SLOTS; ++i) {
      if (timers[i].callback && timers[i].due <= end &&
          (!next || timers[i].due < next->due)) next = &timers[i];
    }
    if (!next) break;
    now_ms = next->due;
    AppTimer event = *next;
    app_timer_cancel(next);
    event.callback(event.data);
  }
  now_ms = end;
}

typedef struct {
  unsigned type, length;
  union { uint8_t uint8, data[464]; uint16_t uint16; uint32_t uint32; } value[1];
} Tuple;
typedef struct { Tuple field[KEY_COUNT]; } DictionaryIterator;
static Tuple *dict_find(DictionaryIterator *it, int key) {
  return it->field[key].length ? &it->field[key] : NULL;
}
static int sends, buzzes, settings[64];
static bool saved[64];
static void (*on_tap)(AccelAxisType, int32_t);
static void (*on_light)(bool);
static BatteryChargeState battery = {80, false, false};
static bool quiet_time, fail_begin, fail_send;
static DictionaryIterator outbox;
static uint32_t sent_word;
static uint16_t sent_draws;
static int app_message_outbox_begin(DictionaryIterator **out) {
  if (fail_begin) return -1;
  memset(&outbox, 0, sizeof(outbox));
  *out = &outbox;
  return APP_MSG_OK;
}
static void dict_write_uint32(DictionaryIterator *it, int key, uint32_t value) {
  assert(it == &outbox && key == MESSAGE_KEY_RequestState && !it->field[key].length);
  it->field[key].length = sizeof(value);
  sent_word = value;
}
static void dict_write_uint16(DictionaryIterator *it, int key, uint16_t value) {
  assert(it == &outbox && key == MESSAGE_KEY_Draws && !it->field[key].length);
  it->field[key].length = sizeof(value);
  sent_draws = value;
}
static void dict_write_end(DictionaryIterator *it) {
  assert(it->field[MESSAGE_KEY_RequestState].length == 4 && it->field[MESSAGE_KEY_Draws].length == 2);
}
static int app_message_outbox_send(void) {
  ++sends;
  return fail_send ? -1 : APP_MSG_OK;
}
#define quiet_time_is_active() quiet_time
#define vibes_long_pulse() (++buzzes)
#define persist_exists(k) saved[k]
#define persist_read_bool(k) (saved[k] && settings[k])
#define persist_read_int(k) (saved[k] ? settings[k] : 0)
#define persist_write_int(k,v) (saved[k] = true, settings[k] = (v))
#define persist_write_bool persist_write_int
#define persist_delete(k) (saved[k] = false)
#define accel_tap_service_subscribe(handler) (on_tap = (handler))
#define accel_tap_service_unsubscribe() (on_tap = NULL)
#define backlight_service_subscribe(handler) (on_light = (handler))
#define backlight_service_unsubscribe() (on_light = NULL)
#define battery_state_service_peek() battery
#define clock_is_24h_style() true

// Ignore drawing, the event loop and system subscriptions. Tests inspect the LCD.
#define app_message_open(...) APP_MSG_OK
#define app_event_loop() ((void)0)
#define app_message_register_inbox_received(...) ((void)0)
#define app_message_deregister_callbacks() ((void)0)
#define APP_LOG(...) ((void)0)
#define battery_state_service_subscribe(...) ((void)0)
#define battery_state_service_unsubscribe() ((void)0)
#define app_focus_service_subscribe(...) ((void)0)
#define app_focus_service_unsubscribe() ((void)0)
#define tick_timer_service_subscribe(...) ((void)0)
#define tick_timer_service_unsubscribe() ((void)0)
#define window_create() NULL
#define window_get_root_layer(...) NULL
#define window_set_window_handlers(...) ((void)0)
#define window_stack_push(w,...) main_window_load(w)
#define window_destroy(w) main_window_unload(w)
#define gbitmap_create_with_resource(id) ((void)(id), NULL)
#define gbitmap_destroy(...) ((void)0)
#define bitmap_layer_create(...) NULL
#define bitmap_layer_set_bitmap(...) ((void)0)
#define bitmap_layer_set_compositing_mode(...) ((void)0)
#define bitmap_layer_destroy(...) ((void)0)
#define layer_create(...) NULL
#define layer_set_update_proc(layer,fn) ((void)(fn))
#define layer_add_child(layer,...) ((void)(layer))
#define layer_destroy(...) ((void)0)
#define layer_mark_dirty(...) ((void)0)

typedef int GColor, GTextAlignment;
typedef struct { int16_t x, y, w, h; } GRect;
enum { GColorBlack, GColorWhite, GTextAlignmentLeft, GTextAlignmentCenter, GTextAlignmentRight };
#define GColorFromHEX(value) (value)
#define GRect(x,y,w,h) ((GRect){(x),(y),(w),(h)})
#define graphics_context_set_fill_color(ctx,c) ((void)(c))
#define graphics_context_set_text_color(ctx,c) ((void)(c))
#define graphics_draw_text(ctx,text,font,rect,flow,align,extra) ((void)(text),(void)(rect),(void)(align))
#define graphics_fill_rect(ctx,rect,...) ((void)(rect))

#endif
