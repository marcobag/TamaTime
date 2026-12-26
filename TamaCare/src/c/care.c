#include <pebble.h>
#include "lcd_symbols.h"

// Only display fields and a short-lived UI ticket cross AppMessage.
// Only the bundled Beeplet plugin contacts the server for Care.
enum Phase { START, READY, SETUP, OFFLINE, WORKING, DONE, LOST, FAILED,
             DENIED, LAUNCH_ERROR, LAUNCHED, UNKNOWN, NEED_BEEPLET, NEED_PERMISSION, CONFIRM };
enum Choice { REFRESH, MEAL, GAME, CLEAN, MEDICINE, SITTER, PLAY, COUNT };
static const char *const titles[] = {
  "Aggiorna", "Dai da mangiare", "Gioca", "Pulisci", "Medicina", "Tata per 1 ora", "Apri TE4P"
};
static const char *const prompts[] = {
  "", "Offrire un pasto?", "Giocare insieme?", "Pulire la stanza?",
  "Dare una dose?", "Attivare la Tata per un’ora?", "Passare al gioco completo?"
};
static const char *const statuses[] = {
  "Cure rapide", "Dati scaduti", "In pausa", "In uso su TE4P", "Conflitto", "Occupato",
  "Non disponibile", "Malato", "Dorme", "Tata attiva"
};
static const uint8_t icons[][8] = {
  { 0x3c,0x42,0x81,0x05,0x07,0x80,0x42,0x3c }, // refresh
  // The four care actions share the watchface's LCD paths instead.
  {0}, {0}, {0}, {0},
  { 0x18,0x3c,0x7e,0xff,0x42,0x5a,0x5a,0x7e }, // home
  { 0x18,0x24,0x42,0x81,0xa5,0x99,0x42,0x3c }, // TE4P
  { 0x00,0x66,0xff,0xff,0xff,0x7e,0x3c,0x18 }, // heart
  { 0x00,0x00,0x01,0x03,0x86,0xcc,0x78,0x30 }, // done
  { 0xff,0x42,0x24,0x18,0x18,0x24,0x7e,0xff }, // pending
  { 0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18 }  // warning
};

#ifdef PBL_COLOR
#define ACCENT GColorFromHEX(0xFF5500)
#define SOFT GColorLightGray
#define WARM GColorFromHEX(0xFFAA55)
#else
#define ACCENT GColorWhite
#define SOFT GColorWhite
#define WARM GColorWhite
#endif

static Window *s_window;
static Layer *s_view;
static AppTimer *s_timeout;
static int s_w, s_h, s_center, s_row, s_half;
static enum Phase s_phase;
static uint8_t s_choice = MEAL, s_mask, s_food, s_mood, s_status, s_work, s_recent, s_pulse;
static char s_name[48];
static uint16_t s_ticket;
static uint32_t s_confirm_at;
static bool s_first = true;

static uint32_t now_ms(void) {
  time_t seconds;
  uint16_t ms;
  time_ms(&seconds, &ms);
  return ((uint32_t)seconds * 1000u) + ms;
}

static void cancel_timeout(void) {
  if (s_timeout) app_timer_cancel(s_timeout);
  s_timeout = NULL;
}

static void phase(enum Phase p) {
  cancel_timeout();
  s_phase = p;
  layer_mark_dirty(s_view);
}

static void expired(void *unused) {
  s_timeout = NULL;
  phase(s_phase == WORKING ? UNKNOWN : OFFLINE);
}

static void wait_for(enum Phase p) {
  phase(p);
  s_timeout = app_timer_register(p == WORKING ? 24000 : 13000, expired, NULL);
  if (!s_timeout) expired(NULL);
}

static bool enabled(int choice) {
  return choice == REFRESH || (s_mask & (1 << (choice - 1)));
}

static void send_request(uint8_t choice) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) { phase(OFFLINE); return; }
  dict_write_uint8(it, MESSAGE_KEY_Action, choice);
  dict_write_uint16(it, MESSAGE_KEY_Ticket, s_ticket);
  dict_write_end(it);
  if (app_message_outbox_send() != APP_MSG_OK) { phase(OFFLINE); return; }
  s_work = choice;
  s_pulse = 0;
  wait_for(choice == REFRESH ? START : WORKING);
}

static void out_failed(DictionaryIterator *it, AppMessageResult error, void *ctx) {
  if (s_phase == WORKING || s_phase == START) {
    cancel_timeout();
    expired(NULL);
  }
}

static uint32_t number(DictionaryIterator *it, int key, uint32_t fallback) {
  Tuple *field = dict_find(it,key);
  if (!field || (field->type != TUPLE_INT && field->type != TUPLE_UINT)) return fallback;
  if (field->length == 1) return field->value->uint8;
  if (field->length == 2) return field->value->uint16;
  if (field->length == 4) return field->value->uint32;
  return fallback;
}

static void receive(DictionaryIterator *it, void *ctx) {
  unsigned p = number(it, MESSAGE_KEY_Phase, 0), stamp = number(it, MESSAGE_KEY_Ticket, 0);
  if (!stamp || stamp >= UINT16_MAX || p == START || p >= CONFIRM || stamp == s_ticket) return;
  s_ticket = stamp;
  s_mask = 0;
  unsigned work = number(it, MESSAGE_KEY_Work, 0);
  if (work < COUNT) s_work = work;
  if (p == READY) {
    Tuple *name = dict_find(it,MESSAGE_KEY_PetName);
    if (name && name->type == TUPLE_CSTRING && name->length && name->length <= sizeof(s_name)) {
      memcpy(s_name, name->value->cstring, name->length);
      s_name[name->length-1] = 0;
    } else {
      snprintf(s_name, sizeof(s_name), "Beeplet Care");
    }
    s_status = number(it, MESSAGE_KEY_Status, 0);
    if (s_status >= sizeof(statuses)/sizeof(statuses[0])) s_status = 0;
    s_recent = number(it, MESSAGE_KEY_Recent, 0);
    s_food = number(it, MESSAGE_KEY_Food, 255);
    s_mood = number(it, MESSAGE_KEY_Mood, 255);
    s_mask = number(it, MESSAGE_KEY_Mask, 0) & 63;
    if (s_first || !enabled(s_choice)) {
      s_choice = REFRESH;
      static const uint8_t priority[] = {MEDICINE, CLEAN, MEAL, GAME, SITTER};
      for (unsigned i = 0; i < sizeof(priority); ++i) {
        if (enabled(priority[i])) { s_choice = priority[i]; break; }
      }
      s_first = false;
    }
  }
  if (p == WORKING) { ++s_pulse; wait_for(WORKING); }
  else phase(p);
}

static void text(GContext *ctx, const char *content, const char *font, int x, int y, int w, int h,
                 GColor color, GTextAlignment align) {
  graphics_context_set_text_color(ctx,color);
  graphics_draw_text(ctx,content,fonts_get_system_font(font),GRect(x,y,w,h),
                     GTextOverflowModeTrailingEllipsis,align,NULL);
}

static void icon(GContext *ctx, int index, int x, int y, int size, GColor color) {
  if (index >= MEAL && index <= MEDICINE) {
    const int offset = 4*size - LCD_GLYPH_SIZE/2;
    lcd_symbol(ctx, index-MEAL, x+offset, y+offset, color);
    return;
  }
  graphics_context_set_fill_color(ctx,color);
  for (int j = 0; j < 8; j++)
    for (int i = 0; i < 8; i++)
      if (icons[index][j] & (0x80 >> i))
        graphics_fill_rect(ctx,GRect(x+i*size,y+j*size,size,size),0,GCornerNone);
}

static void meter(GContext *ctx, int symbol, int x, int y, uint8_t level, GColor color) {
  icon(ctx,symbol,x,y,2,color);
  if (level > 4) {
    text(ctx,"--",FONT_KEY_GOTHIC_18_BOLD,x+18,y-6,32,22,SOFT,GTextAlignmentCenter);
    return;
  }
  for (int i = 0; i < 4; i++) {
    int left = x + 20 + i*9;
    graphics_context_set_fill_color(ctx,color);
    graphics_fill_rect(ctx,GRect(left,y+2,7,12),2,GCornersAll);
    if (i >= level) {
      graphics_context_set_fill_color(ctx,GColorBlack);
      graphics_fill_rect(ctx,GRect(left+1,y+3,5,10),1,GCornersAll);
    }
  }
}

static void menu(GContext *ctx) {
  bool small = s_w == 144;
  int cx = s_w/2, top = small ? 0 : s_h == 260 ? 10 : 4;
  int length = small ? 140 : 160;
  text(ctx,s_name,small ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_24_BOLD,
       cx-length/2,top,length,small ? 21 : 29,ACCENT,GTextAlignmentCenter);
  meter(ctx,1,cx-62,top+(small ? 24 : 34),s_food,GColorWhite);
  meter(ctx,7,cx+8,top+(small ? 24 : 34),s_mood,WARM);
  for (int delta=-1; delta<=1; delta++) {
    uint8_t choice = (s_choice+COUNT+delta)%COUNT;
    int y = s_center+delta*s_row;
    bool focused = delta==0;
    bool ready = enabled(choice);
    int left = cx-s_half;
    GColor ink = focused ? GColorBlack : ready ? GColorWhite : SOFT;
    if (focused) {
      graphics_context_set_fill_color(ctx,ready ? ACCENT : SOFT);
      graphics_fill_rect(ctx,GRect(left,y-s_row/2+1,2*s_half,s_row-2),9,GCornersAll);
    }
    int start = left + (small ? 5 : 10);
    icon(ctx,choice,start,y-8,2,ink);
    text(ctx,titles[choice],small ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_18_BOLD,
         start+21,y-(small ? 10 : 13),2*s_half-(small ? 41 : 48),small ? 19 : 23,ink,GTextAlignmentLeft);
    int right = cx+s_half-(small ? 10 : 14);
    graphics_context_set_fill_color(ctx,ink);
    if (!ready) {
      graphics_fill_rect(ctx,GRect(right-3,y-1,7,2),0,GCornerNone);
    } else if (focused) {
      for (int i=0;i<5;i++) {
        int vx = right + (i>2 ? 4-i : i)*2 - 3;
        graphics_fill_rect(ctx,GRect(vx,y+(i-2)*2,3,3),0,GCornerNone);
      }
    }
  }
  const char *caption = !enabled(s_choice) && s_status == 0 ? "Non serve ora" : statuses[s_status];
  if (s_recent && !s_status && enabled(s_choice)) {
    static const char *const result[] = { "", "Cura riuscita", "Partita persa", "Cura interrotta" };
    if (s_recent < 4) caption = result[s_recent];
  }
  text(ctx,caption,small ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_18_BOLD,
       cx-68,s_center+s_row*3/2+(small ? 0 : 4),136,22,ACCENT,GTextAlignmentCenter);
}

static void draw(Layer *layer, GContext *ctx) {
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,layer_get_bounds(layer),0,GCornerNone);
  if (s_phase == READY) { menu(ctx); return; }
  int cx = s_w/2;
  bool small = s_w==144;
  const char *title = "Beeplet Care", *message = "Lettura in corso", *button = NULL;
  int symbol = 9;
  GColor accent = ACCENT;
  if (s_phase == CONFIRM) {
    title = titles[s_choice];
    message = prompts[s_choice];
    symbol = s_choice;
    button = "Conferma";
  } else if (s_phase == WORKING) {
    title = titles[s_work];
    message = s_work == PLAY ? "Apro il gioco..." : !s_pulse ? "Invio..." :
      "Attendo l’esito. Puoi uscire.";
    // One spinner step per result check, no extra redraw timer.
    if (s_pulse) {
      for (int i=0; i<3; ++i) {
        graphics_context_set_fill_color(ctx,i == (s_pulse-1)%3 ? ACCENT : SOFT);
        graphics_fill_circle(ctx,GPoint(cx-14+14*i,s_h/2+(small ? 48 : 65)),
                             i == (s_pulse-1)%3 ? 5 : 2);
      }
    }
  } else if (s_phase != START) {
    button = "Aggiorna";
    accent = WARM;
    symbol = 10;
    switch (s_phase) {
      case SETUP: title = "Collega Beeplet"; message = "Configura il quadrante Beeplet sul telefono.";
        symbol = 7; accent = ACCENT; break;
      case NEED_BEEPLET: title = "Serve Beeplet 5"; message = "Installa il quadrante e aggiorna l’app Pebble."; break;
      case NEED_PERMISSION: title = "Permessi"; message = "Autorizza Beeplet Care nell’app Pebble."; break;
      case OFFLINE: title = "Senza risposta"; message = "Verifica telefono e server."; break;
      case DONE: title = titles[s_work]; message = s_work == SITTER ? "Tata attiva per un’ora" : "Cura completata";
        accent = ACCENT; symbol = 8; break;
      case LOST: title = "Partita finita"; message = "Questa volta hai perso."; break;
      case FAILED: title = "Cura interrotta"; message = "Controlla lo stato prima di riprovare."; break;
      case DENIED: title = "Stato cambiato"; message = "Aggiorna prima di scegliere una cura."; break;
      case LAUNCH_ERROR: title = "Apri TE4P"; message = "Verifica il permesso di avvio o usa Quick Launch."; break;
      case LAUNCHED: title = "TE4P"; message = "Avvio richiesto"; symbol = 8; accent = ACCENT; break;
      case UNKNOWN: title = "Esito incerto"; message = "Controlla in Beeplet. Nessun altro invio."; break;
      default: break;
    }
  }
  int scale=small ? 3 : 4, top = s_h/2-(small ? 71 : 87);
  icon(ctx,symbol,cx-scale*4,top,scale,accent);
  int y = top + scale*8 + (small ? 0 : 5);
  text(ctx,title,small ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_24_BOLD,
       cx-s_half,y,2*s_half,32,GColorWhite,GTextAlignmentCenter);
  int desc = y+(small ? 25 : 33);
  text(ctx,message,small ? FONT_KEY_GOTHIC_14 : FONT_KEY_GOTHIC_18,
       cx-s_half,desc,2*s_half,small ? 51 : 62,GColorWhite,GTextAlignmentCenter);
  if (button) {
    int w = small ? 112 : 140, h=small ? 29 : 36;
    int by = s_h/2 + (small ? 40 : 52);
    graphics_context_set_fill_color(ctx,accent);
    graphics_fill_rect(ctx,GRect(cx-w/2,by,w,h),10,GCornersAll);
    text(ctx,button,FONT_KEY_GOTHIC_18_BOLD,cx-w/2,by+h/2-13,w,24,GColorBlack,GTextAlignmentCenter);
  }
}

static void scroll(int delta) {
  if (s_phase == CONFIRM) { phase(READY); return; }
  if (s_phase != READY) return;
  s_choice = (s_choice+COUNT+delta)%COUNT;
  layer_mark_dirty(s_view);
}

static void choose(void) {
  if (s_phase == WORKING || s_phase == START) return;
  if (s_phase == CONFIRM) {
    // Ignore rapid double taps. The decision must be made on the confirmation page.
    uint32_t elapsed = now_ms()-s_confirm_at;
    if (elapsed < 450) return;
    if (elapsed > 30000) { phase(DENIED); return; }
    send_request(s_choice);
  } else if (s_phase != READY || s_choice == REFRESH) {
    send_request(REFRESH);
  } else if (enabled(s_choice)) {
    s_confirm_at = now_ms();
    phase(CONFIRM);
  }
}

static void back(void) {
  if (s_phase == CONFIRM) phase(READY);
  else window_stack_pop(true);
}

static void on_up(ClickRecognizerRef ref, void *ctx) { scroll(-1); }
static void on_down(ClickRecognizerRef ref, void *ctx) { scroll(1); }
static void on_select(ClickRecognizerRef ref, void *ctx) { choose(); }
static void on_back(ClickRecognizerRef ref, void *ctx) { back(); }

static void clicks(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP,on_up);
  window_single_click_subscribe(BUTTON_ID_DOWN,on_down);
  window_single_click_subscribe(BUTTON_ID_SELECT,on_select);
  window_single_click_subscribe(BUTTON_ID_BACK,on_back);
}

#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
static void touch(const TouchEvent *event, void *ctx) {
  static int x, y;
  static bool tracking;
  static enum Phase start_phase;
  if (event->type == TouchEvent_Touchdown) {
    tracking = !event->non_navigational;
    x = event->x;
    y = event->y;
    start_phase = s_phase;
    return;
  }
  if (event->type != TouchEvent_Liftoff || !tracking) return;
  tracking = false;
  if (event->non_navigational || start_phase != s_phase || s_phase == START || s_phase == WORKING) return;
  int dx = event->x-x, dy = event->y-y;
  if (dx > 44 && abs(dx)>abs(dy)) { back(); return; }
  if (abs(dy)>28 && abs(dy)>abs(dx)) { scroll(dy>0 ? -1 : 1); return; }
  if (abs(dx)>13 || abs(dy)>13) return;
  if (s_phase == READY) {
    if (abs(x-s_w/2) > s_half || abs(y-s_center) > s_row*3/2) return;
    if (abs(y-s_center) > s_row/2) scroll(y<s_center ? -1 : 1);
    else choose();
  } else if (abs(x-s_w/2)<=70 && y>=s_h/2+52 && y<s_h/2+88) choose();
}
#endif

int main(void) {
  s_window = window_create();
  window_set_background_color(s_window,GColorBlack);
  window_set_click_config_provider(s_window,clicks);
  Layer *root = window_get_root_layer(s_window);
  GRect frame = layer_get_bounds(root);
  s_w = frame.size.w;
  s_h = frame.size.h;
  s_row = s_w == 144 ? 34 : 43;
  s_center = s_h/2+(s_w == 144 ? 11 : 14);
  s_half = s_w == 144 ? 70 : 94;
  s_view = layer_create(frame);
  layer_set_update_proc(s_view,draw);
  layer_add_child(root,s_view);
  window_stack_push(s_window,true);
  app_message_register_inbox_received(receive);
  app_message_register_outbox_failed(out_failed);
  if (app_message_open(384,64) == APP_MSG_OK) wait_for(START);
  else phase(OFFLINE);
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
  touch_service_subscribe(touch,NULL);
#endif
  app_event_loop();
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
  touch_service_unsubscribe();
#endif
  cancel_timeout();
  app_message_deregister_callbacks();
  layer_destroy(s_view);
  window_destroy(s_window);
}
