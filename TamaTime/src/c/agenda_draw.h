#ifndef BEEPLET_AGENDA_DRAW_H
#define BEEPLET_AGENDA_DRAW_H

static void agenda_line(GContext *ctx,int x,int y,int width,GColor ink,const char *text) {
  graphics_context_set_text_color(ctx,ink);
  graphics_draw_text(ctx,text,fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(x,y,width,20),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft,NULL);
}

static GColor agenda_ink(const DayEvent *event) {
  return event->color==0 ? GColorFromHEX(0x55AAFF) : event->color==1 ? GColorFromHEX(0xFFAA55) :
    event->color==2 ? GColorFromHEX(0xAAAAFF) : GColorLightGray;
}

static void agenda_time(char *out,size_t cap,int minute,bool h24) {
  int m=minute%1440;
  if (h24) snprintf(out,cap,"%02d:%02d",m/60,m%60);
  else snprintf(out,cap,"%d:%02d %s",(m/60+11)%12+1,m%60,m<720?"AM":"PM");
}

// The header is always painted by studio_draw at the same coordinates.
static void agenda_draw(GContext *ctx,int cx,int top,const struct tm *tm,
                        const DayPlan *plan,bool round,bool large,bool h24,bool seconds,GColor tint) {
  const int half=round?95:90, left=cx-half;
  const int y=top+(round?(large?59:73):(large?63:80));
  const int start=top+(round?33:large?24:27);
  const int cw=round ? (!large && (seconds || !h24)?4:5) : large?5:6;
  const int ch=round?(large?3:4):(large?4:5);
  dial_clock(ctx,tm,cx,start,cw,ch,h24,s_prefs.leading_zero,seconds,tint);
  const DayEvent *event=plan->next ? plan->next : plan->now;
  const GColor ink=agenda_ink(event);
  const int width=h24?46:65;
  char clock[16]="Ora";
  if (plan->next) agenda_time(clock,sizeof(clock),event->start,h24);
  block(ctx,left,y+6,3,14,ink);
  agenda_line(ctx,left+9,y,width-2,ink,clock);
  int x=left+9+width;
  agenda_line(ctx,x,y,cx+half-x-(plan->simultaneous?28:0),GColorWhite,event->title);
  if (plan->simultaneous) {
    char count[8];
    snprintf(count,sizeof(count),"+%d",plan->simultaneous);
    agenda_line(ctx,cx+half-26,y,26,ink,count);
  }
}

static bool agenda_footer_allowed(void) {
  return s_day.count && s_look && s_studio && !s_stale && !s_showingAttentionIcon &&
      !s_detail[6] && !(s_motion.flags&MOTION_PAUSED) && !(s_detail[5]&0xe8);
}

static void agenda_caption(char *out,size_t cap,const DayPlan *plan,bool h24) {
  char a[12],b[12];
  if (plan->now) {
    agenda_time(b,sizeof(b),plan->now->end,h24);
    snprintf(out,cap,"%s (%s)",plan->now->title,b);
  } else if (plan->after) {
    agenda_time(a,sizeof(a),plan->after->start,h24);
    snprintf(out,cap,"%s  %s",a,plan->after->title);
  } else {
    agenda_time(a,sizeof(a),plan->next->start,h24);
    agenda_time(b,sizeof(b),plan->next->end,h24);
    snprintf(out,cap,"%s - %s",a,b);
  }
}

static int caption_width(const char *caption) {
  return graphics_text_layout_get_content_size(caption,fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
      GRect(0,0,800,24),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft).w;
}

static int caption_half(bool round) { return round ? 74 : 94; }

static bool allow_scroll(void) {
  return s_power.charge_percent>20 || s_power.is_charging || s_power.is_plugged;
}

// Measure only on an explicit wrist gesture. No ticker at rest. The very
// same five-second timeout owns the start hold, one pass and final hold.
static uint8_t scroll_budget(void) {
  if (!agenda_footer_allowed() || !allow_scroll()) return 0;
  time_t now=time(NULL);
  DayPlan plan=agenda_today(localtime(&now));
  if (!plan.now && !plan.after) return 0;
  GRect view=layer_get_unobstructed_bounds(s_dial);
  if (view.size.h!=228 && view.size.h!=260) return 0;
  char caption[56];
  agenda_caption(caption,sizeof(caption),&plan,dial_24h(s_prefs,clock_is_24h_style()));
  int extra=caption_width(caption)-2*caption_half(view.size.w==260);
  return extra<=0 ? 0 : extra<20 ? extra : 20;
}

static void agenda_footer(GContext *ctx,int cx,int y,const DayPlan *plan,bool h24,bool round) {
  const int half=caption_half(round), width=half*2;
  char caption[56];
  agenda_caption(caption,sizeof(caption),plan,h24);
  int w=caption_width(caption);
  if (w<=width) {
    label(ctx,caption,GColorWhite,GRect(cx-half,y,width,23),GTextAlignmentCenter);
  } else if (s_scroll_steps && allow_scroll()) {
    int dx=((w-width+1)*s_scroll_step)/s_scroll_steps;
    agenda_line(ctx,cx-half-dx,y,w+2,GColorWhite,caption);
    // Clip only this strip. Nothing above the strip is redrawn over the pet.
    block(ctx,0,y,cx-half,23,GColorBlack);
    block(ctx,cx+half,y,cx-half,23,GColorBlack);
  } else if (plan->now) {
    // At low power reserve the suffix and ellipsize only the label.
    char end[12],suffix[16];
    agenda_time(end,sizeof(end),plan->now->end,h24);
    snprintf(suffix,sizeof(suffix),"(%s)",end);
    int endw=caption_width(suffix)+2;
    agenda_line(ctx,cx-half,y,width-endw-4,GColorWhite,plan->now->title);
    agenda_line(ctx,cx+half-endw,y,endw,GColorWhite,suffix);
  } else {
    agenda_line(ctx,cx-half,y,width,GColorWhite,caption);
  }
}
#endif
