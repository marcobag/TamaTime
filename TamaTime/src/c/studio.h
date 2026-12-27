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
// No miniature LCD on a wrist look. Use the same food and happiness
// colors as the normal strip and keep space for actionable pet alerts.
static void glance_vitals(GContext *ctx,int cx,int y,bool round,bool valid) {
  if (!valid) return;
  int degrees=0;
  bool temp=s_studio==2 && sky_temperature(&degrees);
  int n=temp?3:2, width=(round?184:180)/n;
  const char *names[]={"Età","Peso","Fuori"};
  for (int i=0;i<n;++i) {
    char value[20]="-";
    if (i==0 && s_detail[3]<100)
      snprintf(value,sizeof(value),"%u %s",s_detail[3],s_detail[3]==1?"anno":"anni");
    if (i==1 && s_detail[4]<100)
      snprintf(value,sizeof(value),"%u %s",s_detail[4],s_detail[5]&16?"g":"oz");
    if (i==2) snprintf(value,sizeof(value),"%d°",degrees);
    int left=cx-n*width/2+i*width;
    label(ctx,names[i],GColorLightGray,GRect(left,y,width,22),GTextAlignmentCenter);
    label(ctx,value,GColorWhite,GRect(left,y+19,width,23),GTextAlignmentCenter);
  }
}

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
  const bool reading=full && s_detail_timer && (show || can_peek());
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,view,0,GCornerNone);
  if (g.header>=0) {
    const bool chord=round && show;
    dial_header(ctx,cx,top+(chord?11:g.header),chord?65:g.inset,tm,p,configured,stale,
                mint,false);
  }
  if (show) {
    agenda_draw(ctx,cx,top,tm,&plan,round,large,clock24,seconds,mint,reading);
  } else {
    if (s_title_timer) reset_titles();
    if (g.sy) dial_clock(ctx,tm,cx,top+g.clock_y,g.sx,g.sy,clock24,s_prefs.leading_zero,seconds,mint);
  }
  if (!g.scale) return;
  const int py=top+g.panel_y, ph=g.height;
  if (reading) {
    if (!show) {
      int x=cx-67,y=py+(ph-94)/2;
      label(ctx,"Sazietà",GColorWhite,GRect(x,y,74,22),GTextAlignmentLeft);
      label(ctx,"Felicità",GColorWhite,GRect(x,y+24,74,22),GTextAlignmentLeft);
      hearts(ctx,cx+15,y+9,s_detail[1],GColorFromHEX(0xFFFF55),GColorDarkGray);
      hearts(ctx,cx+15,y+33,s_detail[2],GColorFromHEX(0xFF55AA),GColorDarkGray);
      block(ctx,cx-72,y+52,144,1,GColorDarkGray);
      glance_vitals(ctx,cx,y+55,round,true);
    }
    if (g.footer>=0 && (show || attention || s_detail[6] || stale || paused ||
        (s_detail[5]&1) || celebrate() || (pair16(s_detail+9)>0 && pair16(s_detail+9)<=120)))
      status_strip(ctx,cx,top+g.footer,configured,stale,paused,attention,tm,
                   show && agenda_rows(&plan).second!=NULL);
    return;
  }
  bool night=false;
  if (world) {
    night=sky_panel(ctx,tm,cx,py,ph,g.half,s_detail[0] && (s_detail[5]&1),lcd);
  } else {
    graphics_context_set_fill_color(ctx,stale ? GColorLightGray : GColorFromHEX(0xAAFFAA));
    graphics_fill_rect(ctx,GRect(cx-g.half,py,2*g.half,ph),10,GCornersAll);
  }
  if (!configured || !has_image) {
    label(ctx,configured?"IN ATTESA":"CONFIGURA BEEPLET",GColorBlack,
          GRect(cx-90,py+ph/2-14,180,25),GTextAlignmentCenter);
  } else {
    // All decoration is behind the image, including on an evolution.
    if (!stale && celebrate()) {
      for (int i=0;i<6;i++) glint(ctx,cx-75+i*30,py+6+(i%2)*(ph-16),GColorFromHEX(0xFF5500));
    }
    int degrees;
    if (world && full && sky_temperature(&degrees))
      lw_reading(ctx,cx,g.half,py,top+g.lcd_y,g.scale,lcd,night,s_weather[0],degrees);
    lcd_draw_cells(ctx,lcd,cx-16*g.scale,top+g.lcd_y,g.scale,world,night);
  }
  if (g.footer>=0)
    status_strip(ctx,cx,top+g.footer,configured,stale,paused,attention,tm,false);
}
#endif
