#ifndef BEEPLET_SITTER_H
#define BEEPLET_SITTER_H

// Context v1 is still 13 bytes. A confirmed automatic care can append an
// action and a little-endian event identifier to the watch's copy only.
enum { SITTER_CONTEXT=13, SITTER_RECEIPT=18, SITTER_WARNING=8 };
typedef struct {
  time_t sampled;
  uint32_t last_id;
  uint16_t minutes;
  uint8_t last_action, notice;
  bool raised;
} Sitter;

static Sitter s_sitter;
static AppTimer *s_notice_timer;

static uint16_t sitter_remaining(void) {
  if (!s_sitter.minutes || !s_configured || s_stale) return 0;
  time_t now=time(NULL);
  if (now<s_sitter.sampled || now-s_sitter.sampled>=EXPIRE_MS/1000) return 0;
  if (s_sitter.minutes==UINT16_MAX) return UINT16_MAX;
  unsigned elapsed=(now-s_sitter.sampled)/60;
  return s_sitter.minutes>elapsed ? s_sitter.minutes-elapsed : 0;
}

static bool sitter_active(void) {
  return sitter_remaining()!=0;
}

static bool sitter_ending(void) {
  unsigned left=sitter_remaining();
  return left && left<=5;
}

static bool sitter_peek(void) {
  return s_detail_timer && sitter_active();
}

static uint8_t sitter_notice(void) {
  return s_sitter.notice && sitter_active() ? s_sitter.notice : 0;
}

static const char *sitter_label(uint8_t code) {
  static const char *const names[]={"","PASTO","SNACK","GIOCO","PULIZIA","MEDICINA","LUCE OFF","RICHIAMO"};
  static const char *const ending[]={"","TATA 1m","TATA 2m","TATA 3m","TATA 4m","TATA 5m"};
  if (code==SITTER_WARNING) {
    unsigned left=sitter_remaining();
    return left<=5 ? ending[left] : "";
  }
  return code<SITTER_WARNING ? names[code] : "";
}

static void sitter_time(char *out,size_t cap,const struct tm *tm,bool compact) {
  if (s_sitter.minutes==UINT16_MAX) {
    snprintf(out,cap,"%s",compact?"MANUALE":"TATA MAN.");
    return;
  }
  // The server rounds remaining minutes up. Anchor the estimate to the
  // received minute so crossing a minute boundary never slides the end.
  int elapsed=(int)(time(NULL)-s_sitter.sampled);
  int end=(tm->tm_hour*3600+tm->tm_min*60+tm->tm_sec+86400-elapsed+
           60*(int)s_sitter.minutes)/60%1440;
  snprintf(out,cap,"%s%02d:%02d",compact?"":"TATA ",end/60,end%60);
}

static void sitter_dismiss(void) {
  cancel_timer(&s_notice_timer);
  s_sitter.notice=0;
  s_sitter.raised=false;
}

static void sitter_clear(void) {
  sitter_dismiss();
  s_sitter.minutes=0;
}

#ifdef HAS_STUDIO
static bool sitter_motion_allowed(void) {
  return s_mode!=STILL && (s_power.charge_percent>20 || s_power.is_charging || s_power.is_plugged);
}

// Piggyback on an already moving LCD or the existing clock tick. A quiet
// face gets just one settling frame, never a recurring animation timer.
static bool sitter_lifted(int second) {
  return sitter_motion_allowed() &&
         (s_sitter.raised || ((time_units==SECOND_UNIT || s_step_timer) && (second&1)));
}
#endif

static void sitter_timeout(void *data) {
  (void)data;
  s_notice_timer=NULL;
  if (s_sitter.raised && sitter_active() && s_focused) {
    s_sitter.raised=false;
    s_notice_timer=app_timer_register(5500,sitter_timeout,NULL);
  }
  if (!s_notice_timer) sitter_dismiss();
  refresh_status();
}

static void sitter_receive(const uint8_t *raw,unsigned len,uint8_t flags) {
  unsigned minutes=s_detail[11] | s_detail[12]<<8;
  if (s_detail[0]!=1 || (s_detail[5]&0xec)!=4 || (flags&(MOTION_STALE|MOTION_PAUSED)) ||
      !minutes || (minutes>1440 && minutes!=UINT16_MAX)) {
    sitter_clear();
    return;
  }
  bool entered=minutes<=5 && (!s_sitter.minutes || s_sitter.minutes>5);
  if (minutes>5 && s_sitter.notice==SITTER_WARNING) sitter_dismiss();
  s_sitter.sampled=time(NULL);
  s_sitter.minutes=minutes;
  uint8_t code=entered ? SITTER_WARNING : 0;
  if (len==SITTER_RECEIPT && raw[13]>=1 && raw[13]<=7) {
    uint32_t id=(uint32_t)raw[14] | (uint32_t)raw[15]<<8 | (uint32_t)raw[16]<<16 | (uint32_t)raw[17]<<24;
    if (s_sitter.last_action!=raw[13] || s_sitter.last_id!=id) {
      code=s_sitter.last_action=raw[13];
      s_sitter.last_id=id;
    }
  }
  // Don't cover an unresolved need or replay a receipt on every minute.
  if (!s_focused || s_detail[6] || (flags&MOTION_ATTENTION)) {
    sitter_dismiss();
    return;
  }
  if (!code) return;
  sitter_dismiss();
#ifdef HAS_STUDIO
  if (s_studio && (s_prefs.info==3 || (s_prefs.info==2 && code!=SITTER_WARNING))) return;
  s_sitter.raised=code!=SITTER_WARNING && sitter_motion_allowed() &&
                  time_units!=SECOND_UNIT && !s_step_timer;
#endif
  s_sitter.notice=code;
  // Only short-lived notices use this one-shot. No polling, radio, vibration
  // or flash writes, even for an indefinite shift.
  s_notice_timer=app_timer_register(s_sitter.raised?500:6000,sitter_timeout,NULL);
  if (!s_notice_timer) sitter_dismiss();
}

// The shield occupies 12 x 13 px. Its inset changes shape as well as colour
// so the five-minute warning also reads on monochrome displays.
static void sitter_draw_shield(GContext *ctx,int x,int y) {
  bool ending=sitter_ending();
#ifdef PBL_COLOR
  GColor color=ending?GColorFromHEX(0xFFAA00):GColorFromHEX(0x55FFAA);
#else
  GColor color=GColorWhite;
#endif
  graphics_context_set_fill_color(ctx,color);
  graphics_fill_rect(ctx,GRect(x+4,y,4,1),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x+2,y+1,8,1),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x,y+2,12,6),0,GCornerNone);
  for (int i=1;i<=5;i++)
    graphics_fill_rect(ctx,GRect(x+i,y+7+i,12-2*i,1),0,GCornerNone);
  graphics_context_set_fill_color(ctx,GColorBlack);
  if (ending) {
    graphics_fill_rect(ctx,GRect(x+5,y+2,2,5),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+5,y+8,2,2),0,GCornerNone);
  } else if (s_sitter.notice && s_sitter.notice<SITTER_WARNING) {
    for (int i=0;i<3;i++)
      graphics_fill_rect(ctx,GRect(x+2+i,y+5+i,2,2),0,GCornerNone);
    for (int i=0;i<5;i++)
      graphics_fill_rect(ctx,GRect(x+4+i,y+7-i,2,2),0,GCornerNone);
  } else {
    graphics_fill_rect(ctx,GRect(x+3,y+4,2,2),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+7,y+4,2,2),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+3,y+5,6,2),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+4,y+7,4,1),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+5,y+8,2,1),0,GCornerNone);
  }
}
#endif
