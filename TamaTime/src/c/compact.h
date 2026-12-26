#ifndef BEEPLET_COMPACT_H
#define BEEPLET_COMPACT_H

#include "numerals.h"
#include "lcd_runs.h"

// Reserve a narrow battery slot on Chalk so the full weekday still fits.
static void compact_header(GContext *ctx, int cx, bool round, const struct tm *tm, GColor accent) {
  const int half = round ? 58 : 68, top = round ? 16 : 2;
  char date[24], power[8];
  dial_date(date,sizeof(date),s_prefs,tm);
  bool icon=s_prefs.battery<2, count=s_prefs.battery==0 || s_prefs.battery==2;
  int width=(icon?16:0)+(count?30:0)+(icon&&count?2:0);
  int end = *date ? cx+half : cx+width/2;
  if (*date) {
    graphics_context_set_text_color(ctx,accent);
#ifdef PBL_PLATFORM_CHALK
    // Measure only when the date or the battery layout changes. A wide
    // weekday plus a 3-digit battery can otherwise wrap on the top chord.
    static char previous[24];
    static int available;
    static bool thin;
    if (available!=2*half-width || strcmp(previous,date)) {
      available=2*half-width;
      snprintf(previous,sizeof(previous),"%s",date);
      thin=graphics_text_layout_get_content_size(date,fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
        GRect(0,0,180,22),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft).w>available-2;
    }
    graphics_draw_text(ctx,date,fonts_get_system_font(thin?FONT_KEY_GOTHIC_14:FONT_KEY_GOTHIC_14_BOLD),
#else
    graphics_draw_text(ctx,date,fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
#endif
                       GRect(cx-half,top,2*half-width,19),GTextOverflowModeTrailingEllipsis,
                       width?GTextAlignmentLeft:GTextAlignmentCenter,NULL);
  }
  if (count) {
    snprintf(power,sizeof(power),"%d%%",s_power.charge_percent);
    graphics_context_set_text_color(ctx,GColorWhite);
    graphics_draw_text(ctx,power,fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(end-width,top,30,19),GTextOverflowModeTrailingEllipsis,
                       !*date && !icon ? GTextAlignmentCenter:GTextAlignmentRight,NULL);
  }
  if (!icon) return;
  int x=end-16, y=top+7;
  graphics_context_set_fill_color(ctx,GColorWhite);
  graphics_fill_rect(ctx,GRect(x,y,14,9),1,GCornersAll);
  graphics_fill_rect(ctx,GRect(x+14,y+3,2,3),0,GCornerNone);
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,GRect(x+1,y+1,12,7),0,GCornerNone);
  graphics_context_set_fill_color(ctx,GColorWhite);
  if (s_power.is_charging) {
    graphics_fill_rect(ctx,GRect(x+6,y+2,2,5),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(x+4,y+4,6,1),0,GCornerNone);
  } else if (s_power.charge_percent) {
    graphics_fill_rect(ctx,GRect(x+2,y+2,(s_power.charge_percent+9)/10,5),0,GCornerNone);
  }
}

static void compact_update(Layer *layer, GContext *ctx) {
#ifdef PBL_PLATFORM_CHALK
  const bool round = true;
#else
  const bool round = false;
#endif
#ifdef PBL_COLOR
  const GColor accent = GColorFromHEX(0x55FFAA), paper = GColorFromHEX(0xAAFFAA);
#else
  const GColor accent = GColorWhite, paper = GColorWhite;
#endif
  const int cx = round ? 90 : 72;
  time_t now = time(NULL);
  const struct tm tm = *localtime(&now);
  const bool large = !s_time_on_big_screen;
  const bool h24 = dial_24h(s_prefs,clock_is_24h_style());
  const bool seconds = time_units == SECOND_UNIT;
  const int hour = h24 ? tm.tm_hour : (tm.tm_hour+11)%12+1;
  const char *status = !s_configured || !s_has_image ? "" : s_stale ? "OFFLINE" :
    (s_motion.flags & MOTION_PAUSED) ? "PAUSA" : s_showingAttentionIcon ? "TI CERCA" : "";
  bool footer = *status || seconds || !h24;

  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,GRect(0,0,2*cx,round?180:168),0,GCornerNone);
  compact_header(ctx,cx,round,&tm,accent);

  // Keep the 120 px clock clear of the upper curve and entirely separate
  // from the actual LCD even when seconds and AM/PM are both requested.
  const int y = round ? 34 : 26, ch = large ? 4 : 5;
  graphics_context_set_fill_color(ctx,GColorWhite);
  int dial = cx - (hour<10 && !s_prefs.leading_zero ? 14 : 0);
  if (hour>=10 || s_prefs.leading_zero) numeral(ctx,hour/10,dial-60,y,4,ch);
  numeral(ctx,hour%10,dial-32,y,4,ch);
  numeral(ctx,tm.tm_min/10,dial+8,y,4,ch);
  numeral(ctx,tm.tm_min%10,dial+36,y,4,ch);
  graphics_context_set_fill_color(ctx,accent);
  for (int i=0; i<2; ++i)
    graphics_fill_rect(ctx,GRect(dial-3,y+(2+4*i)*ch,6,2*ch-1),1,GCornersAll);

  // The full 32x16 LCD fits inside the 180 px circle at scale 4, including
  // the bottom corners. Rectangular models give unused footer space to it.
  const int scale = large ? 4 : 3;
  const int top = y+10*ch+(round ? 5 : large ? 7 : 8);
  const int bottom = round ? 150 : footer ? 145 : 164;
  const int mid = (top+bottom)/2;
  graphics_context_set_fill_color(ctx,paper);
  graphics_fill_rect(ctx,GRect(cx-69,top,138,bottom-top),7,GCornersAll);
  if (!s_configured || !s_has_image) {
    graphics_context_set_text_color(ctx,GColorBlack);
    graphics_draw_text(ctx,s_configured ? "IN ATTESA" : "APRI PEBBLE",
                       fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),GRect(cx-63,mid-13,126,24),
                       GTextOverflowModeTrailingEllipsis,GTextAlignmentCenter,NULL);
  } else {
    lcd_draw_runs(ctx,pet_lcd(),cx-16*scale,mid-8*scale,scale,false);
  }

  if (footer) {
    const char *period = h24 ? "" : tm.tm_hour < 12 ? "AM" : "PM";
    char line[24], tail[12];
    if (seconds) snprintf(tail,sizeof(tail),":%02d%s%s",tm.tm_sec,h24?"":" ",period);
    else snprintf(tail,sizeof(tail),"%s",period);
    bool tight = round && *status && *tail;
    if (tight) {
      // Only 80 px remain at the bottom of the 180 px circle.
      if (s_stale) status="OFF";
      else if (!(s_motion.flags & MOTION_PAUSED)) status="CHIAMA";
    }
    snprintf(line,sizeof(line),"%s%s%s",status,*status && *tail ? "  " : "",tail);
    graphics_context_set_text_color(ctx,GColorWhite);
    graphics_draw_text(ctx,line,fonts_get_system_font(tight ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                       GRect(cx-(round?47:69),round?(tight?150:147):143,round?94:138,23),
                       GTextOverflowModeTrailingEllipsis,GTextAlignmentCenter,NULL);
  }
}
#endif
