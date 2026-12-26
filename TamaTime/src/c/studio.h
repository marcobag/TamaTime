#ifndef TAMA_STUDIO_H
#define TAMA_STUDIO_H

// A small, hand-set 6 x 10 clock. Each row is a six-bit mask, MSB first.
// Render whole horizontal spans, keeping the dial independent of LCD scale.
static const uint8_t digits[10][10] = {
  {30,63,51,51,51,51,51,51,63,30},
  { 6,14,30, 6, 6, 6, 6, 6,31,31},
  {30,63,51, 3, 7,14,28,56,63,63},
  {62,63, 3, 3,30,31, 3, 3,63,62},
  { 7,15,27,51,51,51,63,63, 3, 3},
  {63,63,48,48,62,63, 3,51,63,30},
  {30,63,48,48,62,63,51,51,63,30},
  {63,63, 3, 7, 6,14,12,12,24,24},
  {30,63,51,51,30,63,51,51,63,30},
  {30,63,51,51,63,31, 3, 3,63,30}
};

static void numeral(GContext *ctx, int digit, int x, int y, int w, int h) {
  for (int row = 0; row < 10; row++) {
    unsigned mask = digits[digit][row];
    int i = 0;
    while (i < 6) {
      if (!(mask & (32 >> i))) { i++; continue; }
      int start = i++;
      while (i < 6 && (mask & (32 >> i))) ++i;
      graphics_fill_rect(ctx, GRect(x + start*w, y + row*h, (i-start)*w, h), 0, GCornerNone);
    }
  }
}

static void label(GContext *ctx, const char *text, GColor ink, GRect box, GTextAlignment align) {
  graphics_context_set_text_color(ctx, ink);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

#include "world.h"

static void studio_draw(GContext *ctx, GRect view, const struct tm *tm, bool lcd[16][32],
                        BatteryChargeState p, int mode, bool large, bool seconds,
                        bool configured, bool stale, bool attention, bool paused, bool has_image) {
  static const char *const days[] = {"DOM","LUN","MAR","MER","GIO","VEN","SAB"};
  static const char *const months[] = {"GEN","FEB","MAR","APR","MAG","GIU",
                                       "LUG","AGO","SET","OTT","NOV","DIC"};
  (void)mode;
  const int cx = view.origin.x + view.size.w/2;
  const int top = view.origin.y;
  const int height = view.size.h;
  const bool compact = height < 211;
  const GColor mint = GColorFromHEX(0x55FFAA);
  const GColor amber = GColorFromHEX(0xFFAA00);
  const GColor panel = GColorFromHEX(0xAAFFAA);
  const GColor ink = GColorBlack;
  const bool low = !p.is_plugged && !p.is_charging && p.charge_percent <= 10;
  const bool clock24 = clock_is_24h_style();
  graphics_context_set_fill_color(ctx, ink);
  graphics_fill_rect(ctx, view, 0, GCornerNone);
#ifdef PBL_PLATFORM_GABBRO
  // The round display has a clear central chord for each row.
  const int header = top + 14, inset = 73, footer = top + height - 47;
  for (int side = -1; side <= 1; side += 2) {
    for (int i = -4; i <= 4; i++) {
      int x = cx + side * (120 - i*i);
      int y = top + height/2 + i*15;
      graphics_context_set_fill_color(ctx, i == 0 ? mint : GColorDarkGray);
      graphics_fill_rect(ctx, GRect(x - (i == 0 ? 4 : 2), y-1, i == 0 ? 9 : 5, 3), 0, GCornerNone);
    }
  }
#else
  const int header = top + (compact ? -3 : 1), inset = 90, footer = top + height - 27;
#endif

  char text[24];
  snprintf(text, sizeof(text), "%s %d %s", days[tm->tm_wday], tm->tm_mday, months[tm->tm_mon]);
  label(ctx, text, mint, GRect(cx-inset,header,91,24), GTextAlignmentLeft);
  int bx = cx+inset-21, by = header+9;
  GColor power = low ? amber : GColorWhite;
  snprintf(text, sizeof(text), "%d%%", (int)p.charge_percent);
  label(ctx, text, power, GRect(bx-46,header,41,24), GTextAlignmentRight);
  graphics_context_set_fill_color(ctx, power);
  graphics_fill_rect(ctx, GRect(bx,by,19,11), 2, GCornersAll);
  graphics_fill_rect(ctx, GRect(bx+19,by+3,2,5), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, ink);
  graphics_fill_rect(ctx, GRect(bx+2,by+2,15,7), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, p.is_charging || p.is_plugged ? mint : power);
  if (p.is_charging) {
    graphics_fill_rect(ctx, GRect(bx+8,by+2,3,7), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(bx+5,by+4,9,3), 0, GCornerNone);
  } else if (p.charge_percent) {
    int width = (15*p.charge_percent+99)/100;
    graphics_fill_rect(ctx, GRect(bx+2,by+2,width,7), 0, GCornerNone);
  }

  int scale = large ? 5 : 4;
  if (compact) scale = height >= 186 ? 4 : 3;
  const int room = footer-header-26;
  if (room < 98) scale = 2;
  int ph = 16*scale + (compact ? 8 : 14);
  int ch = (room-ph-8)/10;
  if (ch > (large ? 5 : 7)) ch = large ? 5 : 7;
  if (ch < 2) ch = 2;
  int cw = large ? 5 : 6;
  int gap = (room - ph - 10*ch)/3;
  const int y = header+26+gap, py = y+10*ch+gap+3;
  const int hour = clock24 ? tm->tm_hour : ((tm->tm_hour+11)%12)+1;
  graphics_context_set_fill_color(ctx, GColorWhite);
  numeral(ctx,hour/10,cx-15*cw,y,cw,ch);
  numeral(ctx,hour%10,cx-8*cw,y,cw,ch);
  numeral(ctx,tm->tm_min/10,cx+2*cw,y,cw,ch);
  numeral(ctx,tm->tm_min%10,cx+9*cw,y,cw,ch);
  graphics_context_set_fill_color(ctx, mint);
  for (int i=0; i<2; ++i)
    graphics_fill_rect(ctx, GRect(cx-cw+1,y+(2+4*i)*ch,2*cw-2,2*ch-1), 2, GCornersAll);

  // The face is an LCD viewer only. Draw the confirmed 32 x 16 image intact.
  const int half = 91;
  graphics_context_set_fill_color(ctx, stale ? GColorLightGray : panel);
  graphics_fill_rect(ctx, GRect(cx-half,py,2*half,ph), 12, GCornersAll);
  bool world = s_studio == 2 && !stale && configured && has_image && !s_detail_timer;
  if (world) sky_panel(ctx,tm,cx,py,ph,s_detail[0] && (s_detail[5]&1));
  int lx = cx-16*scale, ly = py+(ph-16*scale)/2;
  if (s_detail_timer && can_peek()) {
    details_panel(ctx,cx,py,ph,lcd);
  } else if (configured && has_image) {
    if (world) {
      // A one-pixel rim separates the native black LCD from the landscape.
      graphics_context_set_fill_color(ctx, GColorWhite);
      for (int row=0; row<16; row++)
        for (int i=0; i<32; i++) if (lcd[row][i])
          graphics_fill_rect(ctx,GRect(lx+scale*i-1,ly+scale*row-1,scale+1,scale+1),0,GCornerNone);
    }
    graphics_context_set_fill_color(ctx, ink);
    for (int row=0; row<16; row++) {
      for (int i=0; i<32; i++) {
        if (lcd[row][i]) {
          graphics_fill_rect(ctx, GRect(lx+scale*i,ly+scale*row,scale-1,scale-1), 0, GCornerNone);
        }
      }
    }
  }
  if (!configured || !has_image) {
    label(ctx, configured ? "IN ATTESA" : "CONFIGURA TAMA LINK", ink,
          GRect(cx-90,py+ph/2-14,180,25), GTextAlignmentCenter);
  }

  if (celebrate() && !stale && !s_detail_timer) {
    for (int i=0;i<6;i++) glint(ctx, cx-75+i*30, py+6+(i%2)*(ph-16), GColorFromHEX(0xFF5500));
  }
  status_strip(ctx,cx,footer,configured,stale,paused,attention,seconds,clock24,tm);
}
#endif
