#ifndef TAMA_STUDIO_H
#define TAMA_STUDIO_H

#include "numerals.h"
#include "lcd_runs.h"

static void label(GContext *ctx, const char *text, GColor ink, GRect box, GTextAlignment align) {
  graphics_context_set_text_color(ctx, ink);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

#include "header.h"
#include "world.h"

#include "dial_layout.h"
#include "agenda_draw.h"

static void studio_draw(GContext *ctx, GRect view, const struct tm *tm, bool lcd[16][32],
                        BatteryChargeState p, int mode, bool large, bool seconds,
                        bool configured, bool stale, bool attention, bool paused, bool has_image) {
  (void)mode;
  const int cx=view.origin.x+view.size.w/2, top=view.origin.y;
  const bool round=view.size.w==260;
  const DialLayout g=dial_layout(round,view.size.h,large);
  // An OS overlay takes precedence. Do not squeeze an event into a reduced
  // viewport or shift the LCD when a row appears or disappears.
  const bool full=round ? view.size.h==260 : view.size.h==228 && view.size.w==200;
  const DayPlan plan=configured && s_studio && full ? agenda_today(tm) : (DayPlan){0};
  const bool show=plan.next || plan.now;
  const GColor mint=dial_accent();
  const bool clock24=dial_24h(s_prefs,clock_is_24h_style());
  const bool world=s_studio==2 && !stale && configured && has_image;
  const bool peek=s_detail_timer && can_peek() && !stale;
  // The five-second card would hide the whole four-second wrist animation.
  // In Living World use the two existing strips and keep the LCD full size.
  const bool strips=world && peek;
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,view,0,GCornerNone);
  const bool caption=show && s_detail_timer && agenda_footer_allowed();
  if (g.header>=0) {
    const bool chord=round && show;
    dial_header(ctx,cx,top+(chord?11:g.header),chord?65:g.inset,tm,p,configured,stale,
                mint,!show && strips && s_prefs.date!=5);
  }
  if (show && !(caption && !plan.next)) {
    agenda_draw(ctx,cx,top,tm,&plan,round,large,clock24,seconds,mint);
  } else {
    if (g.sy) dial_clock(ctx,tm,cx,top+g.clock_y,g.sx,g.sy,clock24,s_prefs.leading_zero,seconds,mint);
  }
  if (!g.scale) return;
  const int py=top+g.panel_y, ph=g.height;
  const bool detail=peek && !world && !show && ph>=60;
  bool night=false;
  if (world) {
    night=sky_panel(ctx,tm,cx,py,ph,g.half,s_detail[0] && (s_detail[5]&1),lcd);
  } else if (detail) {
    details_panel(ctx,cx,py,ph,lcd,g.half,GColorFromHEX(0xAAFFFF));
  } else {
    graphics_context_set_fill_color(ctx,stale ? GColorLightGray : GColorFromHEX(0xAAFFAA));
    graphics_fill_rect(ctx,GRect(cx-g.half,py,2*g.half,ph),10,GCornersAll);
  }
  if (!configured || !has_image) {
    label(ctx,configured?"IN ATTESA":"CONFIGURA BEEPLET",GColorBlack,
          GRect(cx-90,py+ph/2-14,180,25),GTextAlignmentCenter);
  } else if (!detail) {
    // All decoration is behind the image, including on an evolution.
    if (!stale && celebrate()) {
      for (int i=0;i<6;i++) glint(ctx,cx-75+i*30,py+6+(i%2)*(ph-16),GColorFromHEX(0xFF5500));
    }
    int degrees;
    if (world && full && sky_temperature(&degrees))
      lw_reading(ctx,cx,g.half,py,top+g.lcd_y,g.scale,lcd,night,s_weather[0],degrees);
    lcd_draw_cells(ctx,lcd,cx-16*g.scale,top+g.lcd_y,g.scale,world,night);
  }
  if (caption && g.footer>=0)
    agenda_footer(ctx,cx,top+g.footer,&plan,clock24,round);
  else if (g.footer>=0)
    status_strip(ctx,cx,top+g.footer,configured,stale,paused,attention,tm,strips);
}
#endif
