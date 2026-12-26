#ifndef BEEPLET_ORIGINAL_H
#define BEEPLET_ORIGINAL_H

#include "indicators.h"
#include "lcd_symbols.h"

// The stationary egg, screen surround and inactive glyphs are a single
// paletted resource. Only the clock, live LCD and active marks are variable.
static void original_clock(GContext *ctx, int cx, int top, const struct tm *tm) {
  bool h24 = dial_24h(s_prefs,clock_is_24h_style()), seconds = time_units == SECOND_UNIT;
  int hour = h24 ? tm->tm_hour : ((tm->tm_hour+11)%12)+1;
  int sx = 2;
  int sy = s_swap ? 2 : 3;
  int y = top + (s_swap ? 15 : 13);
  int x = cx - (seconds || !h24 ? 15 : 0);
  GColor ink = GColorFromHEX(0x000055);
  graphics_context_set_fill_color(ctx,ink);
  if (hour<10 && !s_prefs.leading_zero) x-=7*sx/2;
  else numeral(ctx,hour/10,x-15*sx,y,sx,sy);
  numeral(ctx,hour%10,x-8*sx,y,sx,sy);
  numeral(ctx,tm->tm_min/10,x+2*sx,y,sx,sy);
  numeral(ctx,tm->tm_min%10,x+9*sx,y,sx,sy);
  for (int j=0;j<2;j++) block(ctx,x-sx+1,y+(2+j*4)*sy,2*sx-1,2*sy-1,ink);
  if (seconds || !h24) {
    char small[5];
    int row = y+5*sy-13;
    if (seconds) {
      snprintf(small,sizeof(small),"%02d",tm->tm_sec);
      graphics_context_set_text_color(ctx,ink);
      graphics_draw_text(ctx,small,fonts_get_system_font(h24?FONT_KEY_GOTHIC_18_BOLD:FONT_KEY_GOTHIC_14_BOLD),
                         GRect(x+32,row-(h24?0:4),27,21),GTextOverflowModeTrailingEllipsis,GTextAlignmentCenter,NULL);
    }
    if (!h24) {
      graphics_context_set_text_color(ctx,ink);
      graphics_draw_text(ctx,tm->tm_hour<12?"AM":"PM",fonts_get_system_font(seconds?FONT_KEY_GOTHIC_14_BOLD:FONT_KEY_GOTHIC_18_BOLD),
                         GRect(x+32,row+(seconds?8:0),27,21),GTextOverflowModeTrailingEllipsis,GTextAlignmentCenter,NULL);
    }
  }
}

static void original_stats(GContext *ctx, int cx, int cy, int scale) {
  const GColor paper=GColorFromHEX(0xFFFFAA);
  int half=scale*16;
  block(ctx,cx-half-4,cy-scale*8,2*half+8,scale*16,paper);
  for (int row=0; row<2; ++row) {
    int y=cy+(row?-7:-22);
    graphics_context_set_text_color(ctx,GColorBlack);
    graphics_draw_text(ctx,row?"Gioia":"Cibo",fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(cx-43,y-5,34,19),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft,NULL);
    hearts(ctx,cx-9,y+1,s_detail[1+row],GColorBlack,GColorLightGray);
  }
  if (s_detail[3]<100 && s_detail[4]<100) {
    char line[24];
    snprintf(line,sizeof(line),"%d %s / %d %s",s_detail[3],s_detail[3]==1?"anno":"anni",
             s_detail[4],s_detail[5]&16?"g":"oz");
    graphics_context_set_text_color(ctx,GColorBlack);
    graphics_draw_text(ctx,line,fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(cx-half-4,cy+5,2*half+8,19),GTextOverflowModeTrailingEllipsis,GTextAlignmentCenter,NULL);
  }
}

static void original_draw(GContext *ctx, GRect view, const struct tm *tm, bool lcd[16][32]) {
  bool round=view.size.w==260;
  int cx=view.origin.x+view.size.w/2, cy=view.origin.y+(round ? 148 : 129);
  dial_header(ctx,cx,view.origin.y+(round?12:-2),round?71:89,tm,s_power,
              s_configured,s_stale,GColorFromHEX(0xFFFFAA));
  int scale=s_swap?4:3, pitch=s_swap?33:27;
  bool peek=s_detail_timer && can_peek();
  bool paused=(s_motion.flags & MOTION_PAUSED)!=0;
  bool stale=s_stale || (s_detail[0] && (s_detail[5]&128));
  original_clock(ctx,cx,view.origin.y+(round ? 44 : 24),tm);
  uint8_t active=s_configured && s_has_image ?
    beeplet_indicators(s_detail,s_showingAttentionIcon,stale,paused,peek) : 0;
  for (int i=0; i<8; ++i) {
    if (!(active & (1u<<i))) continue;
    int x=cx-2*pitch+(i%4)*pitch+pitch/2;
    int y=cy+(i<4?-1:1)*(8*scale+16);
    graphics_context_set_fill_color(ctx,GColorBlack);
    graphics_fill_rect(ctx,GRect(x-13,y-13,26,26),5,GCornersAll);
    lcd_symbol(ctx,i,x-14,y-14,GColorWhite);
  }
  if (!s_configured || !s_has_image) {
    block(ctx,cx-50,cy-20,100,40,GColorFromHEX(0xFFFFAA));
    label(ctx,s_configured?"IN ATTESA":"BEEPLET",GColorBlack,GRect(cx-51,cy-22,102,22),GTextAlignmentCenter);
    label(ctx,s_configured?"DEL PET":"APRI PEBBLE",GColorBlack,GRect(cx-51,cy-4,102,22),GTextAlignmentCenter);
  } else if (peek) {
    original_stats(ctx,cx,cy,scale);
  } else {
    graphics_context_set_fill_color(ctx,GColorBlack);
    for (int y=0;y<16;y++) for (int x=0;x<32;x++) {
      if (lcd[y][x]) graphics_fill_rect(ctx,GRect(cx+(x-16)*scale,cy+(y-8)*scale,
                                                scale,scale),0,GCornerNone);
    }
  }
  if (s_configured && s_has_image && (stale ? s_prefs.disconnect==0 : paused)) {
    char warning[24]="PAUSA";
    if (stale) offline_line(warning,sizeof(warning),tm,true);
    block(ctx,cx-48,cy+scale*8+3,96,25,GColorBlack);
    label(ctx,warning,GColorWhite,GRect(cx-48,cy+scale*8+2,96,24),GTextAlignmentCenter);
  }
}

#endif
