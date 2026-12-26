#ifndef BEEPLET_ORIGINAL_H
#define BEEPLET_ORIGINAL_H

#include "indicators.h"
#include "lcd_symbols.h"
#include "plates.h"

// One cached plate per size, no shell behind the time or the live LCD.
static void original_clock(GContext *ctx, int cx, int top, const struct tm *tm,
                           const OriginalLayout *layout) {
  const bool h24 = dial_24h(s_prefs, clock_is_24h_style());
  const bool seconds = time_units == SECOND_UNIT;
  int sx = (seconds || !h24) ? 5 : layout->sx;
  int sy = layout->sy, y = top + layout->clock_y;
  int center = cx - (seconds || !h24 ? 15 : 0);
  modern_clock(ctx, tm, center, y, sx, sy, h24, GColorFromHEX(0xFFFFAA));
  if (seconds || !h24) {
    int hour = h24 ? tm->tm_hour : ((tm->tm_hour+11)%12)+1;
    int x = center+15*sx+3 - (hour<10 && !s_prefs.leading_zero ? 7*sx/2 : 0);
    int middle = y+5*sy-13;
    if (seconds) {
      char value[5];
      snprintf(value,sizeof(value),"%02d",tm->tm_sec);
      label(ctx,value,GColorWhite,GRect(x,middle-(h24?0:9),27,22),GTextAlignmentCenter);
    }
    if (!h24) {
      label(ctx,tm->tm_hour<12?"AM":"PM",GColorWhite,
            GRect(x,middle+(seconds?9:0),27,22),GTextAlignmentCenter);
    }
  }
}

static void original_draw(GContext *ctx, GRect view, const struct tm *tm, bool lcd[16][32]) {
  const bool round=view.size.w==260;
  const OriginalLayout *g=&original_layout[2*round+s_swap];
  const int cx=view.origin.x+view.size.w/2, cy=view.origin.y+g->cy;
  const int offset=g->scale*8+15;
  const bool peek=s_detail_timer && can_peek();
  const bool paused=(s_motion.flags & MOTION_PAUSED) || (s_detail[0] && (s_detail[5]&8));
  const bool stale=s_stale || (s_detail[0] && (s_detail[5]&128));
  dial_header(ctx,cx,view.origin.y+(round?15:-2),round?72:89,tm,s_power,
              s_configured,stale,GColorFromHEX(0xFFFFAA),false);
  original_clock(ctx,cx,view.origin.y,tm,g);
  uint8_t active=s_configured && s_has_image ?
    beeplet_indicators(s_detail,s_showingAttentionIcon,stale,paused,peek) : 0;
  for (int i=0; i<8; ++i) {
    if (!(active & (1u<<i))) continue;
    int x=cx+(2*(i%4)-3)*g->pitch/2;
    int y=cy+(i<4?-offset:offset);
    graphics_context_set_fill_color(ctx,GColorBlack);
    graphics_fill_rect(ctx,GRect(x-14,y-14,28,28),5,GCornersAll);
    lcd_symbol(ctx,i,x-14,y-14,GColorWhite);
  }
  if (!s_configured || !s_has_image) {
    label(ctx,s_configured?"IN ATTESA DEL PET":"CONFIGURA BEEPLET",GColorBlack,
          GRect(cx-85,cy-13,170,24),GTextAlignmentCenter);
  } else if (peek) {
    details_panel(ctx,cx,cy-38,76,lcd,86,GColorWhite);
  } else {
    lcd_draw_runs(ctx,lcd,cx-16*g->scale,cy-8*g->scale,g->scale,false);
  }
  if (s_configured && s_has_image && (stale ? s_prefs.disconnect==0 : paused)) {
    char warning[24]="PAUSA";
    if (stale) offline_line(warning,sizeof(warning),tm,false);
    // Replace the entire lower row, including the outermost marks.
    block(ctx,cx-2*g->pitch,cy+offset-13,4*g->pitch,26,GColorBlack);
    label(ctx,warning,GColorWhite,GRect(cx-67,cy+offset-13,134,24),GTextAlignmentCenter);
  } else if (sitter_notice() && !s_showingAttentionIcon && !s_detail[6]) {
    block(ctx,cx-2*g->pitch,cy+offset-14,4*g->pitch,28,GColorBlack);
    care_notice(ctx,cx,cy+offset-13,sitter_notice(),tm->tm_sec);
  }
}

#endif
