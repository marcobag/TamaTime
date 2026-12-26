#ifndef BEEPLET_HEADER_H
#define BEEPLET_HEADER_H

static GColor dial_accent(void) {
  switch (s_prefs.accent) {
    case 1: return GColorWhite;
    case 2: return GColorFromHEX(0x55AAFF);
    case 3: return GColorFromHEX(0xFFAA00);
    case 4: return GColorFromHEX(0xFF5555);
    case 5: return GColorFromHEX(0xAA55FF);
    default: return GColorFromHEX(0x55FFAA);
  }
}

static void dial_header(GContext *ctx, int cx, int y, int inset, const struct tm *tm,
                        BatteryChargeState p, bool configured, bool stale, GColor tint, bool peek) {
  char date[24], percent[8];
  bool shield=sitter_active();
  // Keep the footer free for urgent needs or an ongoing receipt. Originale
  // also keeps both rows of LCD indicators intact when looking up the end.
  bool end_in_header=sitter_peek() && (!s_studio || s_detail[6] || s_showingAttentionIcon || sitter_notice());
  bool stats=!end_in_header && peek && s_detail[3]<100 && s_detail[4]<100;
  if (end_in_header) sitter_time(date,sizeof(date),tm,false);
  else if (stats) {
    snprintf(date,sizeof(date),"%d %s  %d %s",s_detail[3],s_detail[3]==1?"anno":"anni",
             s_detail[4],s_detail[5]&16?"g":"oz");
  } else dial_date(date,sizeof(date),s_prefs,tm);
  bool has_date=*date!=0, has_battery=s_prefs.battery!=3;
  bool battery_icon=s_prefs.battery<=1, count=s_prefs.battery==0 || s_prefs.battery==2;
  bool quiet=s_prefs.quiet_icon && quiet_time_is_active();
  bool offline=s_prefs.disconnect==1 && (!s_phone_connected || (configured && stale));
  int marks=14*((int)quiet+(int)offline+(int)shield);
  int battery_width=(count?38:0)+(battery_icon?21:0)+(count&&battery_icon?3:0);
  bool single=(has_date!=has_battery) && !marks;
  int end=!has_date ? cx+(battery_width+marks)/2 : cx+inset;
  int free_right=has_battery ? end-battery_width : cx+inset;
  int mark_x=has_date ? free_right-marks-1 : end-battery_width-marks;
  if (has_date) {
    int width=(marks ? mark_x : free_right)-cx+inset-1;
    // Three status symbols can coincide on the smaller round chord.
    // Keep a complete date instead of letting the font wrap below the bar.
    bool long_date=s_prefs.date==0 || s_prefs.date==6 || s_prefs.date==7;
    const bool narrow=width<52 || (width<86 && (stats || long_date || end_in_header));
    if (end_in_header) {
      if (width<74) sitter_time(date,sizeof(date),tm,true);
    } else if (stats && width<52) {
      snprintf(date,sizeof(date),"%da",s_detail[3]);
    } else if (stats && width<76) {
      snprintf(date,sizeof(date),"%da %d%s",s_detail[3],s_detail[4],s_detail[5]&16?"g":"oz");
    } else if (width<52 && s_prefs.date!=4) {
      snprintf(date,sizeof(date),"%02d/%02d",tm->tm_mday,tm->tm_mon+1);
    } else if (!stats && long_date && width<64) {
      DialPrefs shorter=s_prefs;
      shorter.date=s_prefs.date==0 ? 1 : 3;
      dial_date(date,sizeof(date),shorter,tm);
    }
    graphics_context_set_text_color(ctx,tint);
    graphics_draw_text(ctx,date,fonts_get_system_font(narrow?FONT_KEY_GOTHIC_14_BOLD:FONT_KEY_GOTHIC_18_BOLD),
                       GRect(cx-inset,y+(narrow?3:0),single?2*inset:width,24),
                       GTextOverflowModeTrailingEllipsis,single?GTextAlignmentCenter:GTextAlignmentLeft,NULL);
  }
  if (quiet) {
    graphics_context_set_fill_color(ctx,tint);
    graphics_fill_circle(ctx,GPoint(mark_x+6,y+14),5);
    graphics_context_set_fill_color(ctx,GColorBlack);
    graphics_fill_circle(ctx,GPoint(mark_x+9,y+12),4);
    mark_x+=14;
  }
  if (offline) {
    graphics_context_set_fill_color(ctx,GColorFromHEX(0xFFAA00));
    graphics_fill_rect(ctx,GRect(mark_x+2,y+7,9,14),2,GCornersAll);
    graphics_context_set_fill_color(ctx,GColorBlack);
    graphics_fill_rect(ctx,GRect(mark_x+3,y+9,7,9),0,GCornerNone);
    graphics_context_set_fill_color(ctx,GColorFromHEX(0xFFAA00));
    for (int i=0;i<11;i++) graphics_fill_rect(ctx,GRect(mark_x+11-i,y+8+i,2,2),0,GCornerNone);
    mark_x+=14;
  }
  if (shield) sitter_draw_shield(ctx,mark_x+1,y+8);
  if (!has_battery) return;
  bool external=p.is_charging || p.is_plugged;
  GColor power=external?tint:p.charge_percent<=10?GColorFromHEX(0xFFAA00):GColorWhite;
  if (count) {
    snprintf(percent,sizeof(percent),"%d%%",(int)p.charge_percent);
    label(ctx,percent,power,GRect(end-(battery_icon?62:38),y,38,24),
          single && !battery_icon?GTextAlignmentCenter:GTextAlignmentRight);
  }
  if (!battery_icon) return;
  int bx=end-21, by=y+9;
  graphics_context_set_fill_color(ctx,power);
  graphics_fill_rect(ctx,GRect(bx,by,19,11),2,GCornersAll);
  graphics_fill_rect(ctx,GRect(bx+19,by+3,2,5),0,GCornerNone);
  graphics_context_set_fill_color(ctx,GColorBlack);
  graphics_fill_rect(ctx,GRect(bx+2,by+2,15,7),0,GCornerNone);
  graphics_context_set_fill_color(ctx,power);
  if (p.is_charging) {
    graphics_fill_rect(ctx,GRect(bx+8,by+2,3,7),0,GCornerNone);
    graphics_fill_rect(ctx,GRect(bx+5,by+4,9,3),0,GCornerNone);
  } else if (p.charge_percent) {
    graphics_fill_rect(ctx,GRect(bx+2,by+2,(15*p.charge_percent+99)/100,7),0,GCornerNone);
  }
}

static void offline_line(char *text, size_t size, const struct tm *tm, bool compact) {
  snprintf(text,size,"OFFLINE");
  time_t now=time(NULL);
  if (s_last_sync && now>=s_last_sync) {
    const struct tm *last=localtime(&s_last_sync);
    if (last && last->tm_year==tm->tm_year && last->tm_yday==tm->tm_yday) {
      snprintf(text,size,"%s %02d:%02d",compact?"OFF":"OFFLINE",last->tm_hour,last->tm_min);
    }
  }
}

#endif
