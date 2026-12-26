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

static void modern_clock(GContext *ctx, const struct tm *tm, int cx, int y, int cw, int ch,
                         bool clock24, GColor mint) {
  const int hour = clock24 ? tm->tm_hour : ((tm->tm_hour+11)%12)+1;
  graphics_context_set_fill_color(ctx, GColorWhite);
  int dial_x=cx-(hour<10 && !s_prefs.leading_zero ? 7*cw/2 : 0);
  if (hour>=10 || s_prefs.leading_zero) numeral(ctx,hour/10,dial_x-15*cw,y,cw,ch);
  numeral(ctx,hour%10,dial_x-8*cw,y,cw,ch);
  numeral(ctx,tm->tm_min/10,dial_x+2*cw,y,cw,ch);
  numeral(ctx,tm->tm_min%10,dial_x+9*cw,y,cw,ch);
  graphics_context_set_fill_color(ctx, mint);
  for (int i=0; i<2; ++i)
    graphics_fill_rect(ctx, GRect(dial_x-cw+1,y+(2+4*i)*ch,2*cw-2,2*ch-1), 2, GCornersAll);

}

static void studio_draw(GContext *ctx, GRect view, const struct tm *tm, bool lcd[16][32],
                        BatteryChargeState p, int mode, bool large, bool seconds,
                        bool configured, bool stale, bool attention, bool paused, bool has_image) {
  (void)mode;
  const int cx=view.origin.x+view.size.w/2, top=view.origin.y;
  const DialLayout g=dial_layout(view.size.w==260,view.size.h,large);
  const GColor mint=dial_accent();
  const bool clock24=dial_24h(s_prefs,clock_is_24h_style());
  const bool world=s_studio==2 && !stale && configured && has_image;
  const bool peek=s_detail_timer && can_peek() && !stale;
  // The five-second card would hide the whole four-second wrist animation.
  // In Living World use the two existing strips and keep the LCD full size.
  const bool strips=world && peek;
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,view,0,GCornerNone);
  if (g.header>=0) dial_header(ctx,cx,top+g.header,g.inset,tm,p,configured,stale,mint,strips);
  if (g.sy) modern_clock(ctx,tm,cx,top+g.clock_y,g.sx,g.sy,clock24,mint);
  if (!g.scale) return;
  const int py=top+g.panel_y, ph=g.height;
  const bool detail=peek && !world && ph>=60;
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
    lcd_draw_cells(ctx,lcd,cx-16*g.scale,top+g.lcd_y,g.scale,world,night);
  }
  if (g.footer>=0)
    status_strip(ctx,cx,top+g.footer,configured,stale,paused,attention,seconds,clock24,tm,strips);
}
#endif
