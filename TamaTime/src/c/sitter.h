#ifndef BEEPLET_SITTER_H
#define BEEPLET_SITTER_H

// Consume the 13-byte v1 state. Ignore any legacy 5.5 receipt suffix.
enum { SITTER_CONTEXT=13, SITTER_RECEIPT=18 };
typedef struct {
  time_t sampled;
  uint16_t minutes;
} Sitter;

static Sitter s_sitter;

static uint16_t sitter_minutes(const uint8_t *c,uint8_t flags) {
  unsigned minutes=c[11] | c[12]<<8;
  if (c[0]!=1 || (c[5]&0xec)!=4 || (flags&(MOTION_STALE|MOTION_PAUSED)) ||
      (minutes>1440 && minutes!=UINT16_MAX)) return 0;
  return minutes;
}

static void sitter_clear(void) {
  s_sitter=(Sitter){0};
}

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

// The same 12 x 13 px shield is used for timed and manual shifts.
static void sitter_draw_shield(GContext *ctx,int x,int y) {
#ifdef PBL_COLOR
  GColor color=GColorFromHEX(0x55FFAA);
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
  graphics_fill_rect(ctx,GRect(x+3,y+4,2,2),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x+7,y+4,2,2),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x+3,y+5,6,2),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x+4,y+7,4,1),0,GCornerNone);
  graphics_fill_rect(ctx,GRect(x+5,y+8,2,1),0,GCornerNone);
}
#endif
