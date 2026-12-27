#ifndef BEEPLET_AGENDA_DRAW_H
#define BEEPLET_AGENDA_DRAW_H
#include "agenda_motion.h"

// Cache widths by slot, never a second copy of an event name. Ordinary
// cache confirmations preserve the reading position on minute boundaries.
static uint16_t s_title_width[DAY_MAX_ROWS][2];
static int s_title_slot=-1;
static uint32_t s_title_epoch, s_reading_elapsed;
static unsigned s_reading_wait;
static AppTimer *s_title_timer;

static uint32_t reading_ms(void) {
  time_t seconds;
  uint16_t ms;
  time_ms(&seconds,&ms);
  return (uint32_t)seconds*1000u+ms;
}

static void reset_titles(void) {
  cancel_timer(&s_title_timer);
  s_reading_wait=0;
  s_title_slot=-1;
  memset(s_title_width,0,sizeof(s_title_width));
}

static void wake_title(void *data) {
  (void)data;
  s_title_timer=NULL;
  // Use the same relative time base as close_details. A wall clock
  // correction during a glance must never jump past the second title.
  if (s_detail_timer) s_reading_elapsed+=s_reading_wait;
  s_reading_wait=0;
  if (s_focused && s_studio && s_configured) refresh_status();
}

static bool saving_power(void) {
  return s_power.charge_percent<=20 && !s_power.is_charging && !s_power.is_plugged;
}

static void title_update(unsigned wait,bool expanded) {
  // A live walk already repaints the dial. Do not start a parallel ticker
  // for it. If the title fits there is no animation at all.
  if (!s_focused || !wait || (!expanded && (s_step_timer ||
      (time_units==SECOND_UNIT && wait>=1000)))) {
    cancel_timer(&s_title_timer);
    s_reading_wait=0;
    return;
  }
  if (!s_title_timer) {
    s_reading_wait=expanded?wait:0;
    s_title_timer=app_timer_register(wait,wake_title,NULL);
  }
}

static GFont title_font(bool expanded) {
  return fonts_get_system_font(expanded ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);
}

static int title_width(const DayEvent *event,bool expanded) {
  uint16_t *value=&s_title_width[event-s_day.events][expanded];
  if (!*value)
    *value=graphics_text_layout_get_content_size(event->title,title_font(expanded),
        GRect(0,0,1800,32),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft).w;
  return *value;
}

// Only the title travels. Clip it first and then paint the fixed labels
// and rail, keeping every pixel of the time and the next line untouched.
static void draw_title(GContext *ctx,const DayEvent *event,int x,int y,int width,int right,
                       bool expanded,int offset) {
  const int w=title_width(event,expanded);
  const int h=expanded?30:20;
  graphics_context_set_text_color(ctx,GColorWhite);
  graphics_draw_text(ctx,event->title,title_font(expanded),GRect(x-offset,y,w+4,h),
                     GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft,NULL);
  if (offset>0) block(ctx,0,y+2,x,h-1,GColorBlack);
  if (w+4>width) block(ctx,x+width,y+2,right-x-width,h-1,GColorBlack);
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

static void relative_time(char *out,size_t cap,int minutes) {
  if (minutes<60) snprintf(out,cap,"tra %d min",minutes);
  else if (minutes%60) snprintf(out,cap,"tra %dh %02d",minutes/60,minutes%60);
  else snprintf(out,cap,"tra %dh",minutes/60);
}

static int reading_half(bool round) { return round ? 95 : 90; }

static int expanded_extra(const DayEvent *e,bool round) {
  if (!e) return 0;
  int overflow=title_width(e,true)-(2*reading_half(round)-9);
  return overflow>0 ? overflow : 0;
}

static const DayEvent *first_row(const DayPlan *p) { return p->next ? p->next : p->now; }
static const DayEvent *second_row(const DayPlan *p) {
  return !p->next ? NULL : p->now ? p->now : p->after;
}

static unsigned prepare_reading(void) {
  reset_titles();
  s_reading_elapsed=0;
  if (!s_studio || !s_day.count) return 5000;
  time_t now=time(NULL);
  DayPlan p=agenda_today(localtime(&now));
  bool round=layer_get_bounds(s_dial).size.w==260;
  return detail_duration(expanded_extra(first_row(&p),round),expanded_extra(second_row(&p),round));
}

static void inline_event(GContext *ctx,int cx,int y,bool round,const DayPlan *plan,bool h24) {
  const DayEvent *event=first_row(plan);
  const int half=reading_half(round), left=cx-half;
  const int clock_width=h24?46:65;
  const int x=left+9+clock_width;
  const int width=cx+half-x-(plan->simultaneous?28:0);
  uint32_t now=reading_ms();
  int slot=(int)(event-s_day.events);
  if (slot!=s_title_slot || now-s_title_epoch>86400000u) {
    s_title_epoch=now;
    s_title_slot=slot;
  }
  int extra=title_width(event,false)-width;
  TitleFrame frame=title_frame(extra,now-s_title_epoch,false,1800,saving_power()?1000:300);
  draw_title(ctx,event,x,y,width,2*cx,false,frame.offset);
  title_update(frame.wait,false);
  char clock[16]="Ora";
  if (plan->next) agenda_time(clock,sizeof(clock),event->start,h24);
  GColor ink=agenda_ink(event);
  block(ctx,left,y+6,3,14,ink);
  label(ctx,clock,ink,GRect(left+9,y,clock_width-1,21),GTextAlignmentLeft);
  if (plan->simultaneous) {
    char count[8];
    snprintf(count,sizeof(count),"+%d",plan->simultaneous);
    label(ctx,count,ink,GRect(cx+half-26,y,26,21),GTextAlignmentRight);
  }
}

// The first appointment remains on the same axis as its compact time.
// The second row is the current event, or the one following the next.
static void expanded_row(GContext *ctx,int cx,int y,bool round,const DayEvent *event,
                         int minute,bool current,bool h24,int offset,int extra) {
  int half=reading_half(round),left=cx-half,x=left+9,width=2*half-9;
  char clock[28],time_str[12],relative[24];
  GColor ink=agenda_ink(event);
  agenda_time(time_str,sizeof(time_str),current?event->end:event->start,h24);
  if (current) {
    snprintf(clock,sizeof(clock),"Ora (%s)",time_str);
    int end=event->end-minute;
    if (end<60) snprintf(relative,sizeof(relative),"%d min",end);
    else if (end%60) snprintf(relative,sizeof(relative),"%dh %02d",end/60,end%60);
    else snprintf(relative,sizeof(relative),"%dh",end/60);
  } else {
    if (extra) snprintf(clock,sizeof(clock),"%s  +%d",time_str,extra);
    else snprintf(clock,sizeof(clock),"%s",time_str);
    relative_time(relative,sizeof(relative),event->start-minute);
  }
  draw_title(ctx,event,x,y+18,width,2*cx,true,offset);
  block(ctx,left,y+6,3,38,ink);
  label(ctx,clock,ink,GRect(x,y,h24?92:103,22),GTextAlignmentLeft);
  label(ctx,relative,GColorLightGray,GRect(cx+half-77,y,77,22),GTextAlignmentRight);
  if (current) {
    int w=(minute-event->start)*width/(event->end-event->start);
    block(ctx,x,y+50,width,2,GColorDarkGray);
    if (w) block(ctx,x,y+50,w,2,ink);
  }
}

static void agenda_draw(GContext *ctx,int cx,int top,const struct tm *tm,
                        const DayPlan *plan,bool round,bool large,bool h24,bool seconds,GColor tint,
                        bool expanded) {
  const int y=top+(round?(large?59:73):(large?63:80));
  const int start=top+(round?33:large?24:27);
  const int cw=round ? (!large && (seconds || !h24)?4:5) : large?5:6;
  const int ch=round?(large?3:4):(large?4:5);
  // On Round 2 the mask for the compact title touches the bottom of the
  // numerals. Paint those last so the entire clock stays unchanged.
  if (!expanded) inline_event(ctx,cx,y,round,plan,h24);
  dial_clock(ctx,tm,cx,start,cw,ch,h24,s_prefs.leading_zero,seconds,tint);
  if (!expanded) return;
  const int minute=tm->tm_hour*60+tm->tm_min;
  const DayEvent *a=first_row(plan),*b=second_row(plan);
  const int first=expanded_extra(a,round);
  const unsigned step=saving_power()?450:135;
  uint32_t elapsed=s_reading_elapsed;
  TitleFrame fa=title_frame(first,elapsed,true,700,step);
  TitleFrame fb=title_frame(expanded_extra(b,round),elapsed,true,title_start(first),step);
  expanded_row(ctx,cx,y,round,a,minute,a==plan->now,h24,fa.offset,plan->simultaneous);
  int y2=top+(round?139:large?131:141);
  if (b) {
    expanded_row(ctx,cx,y2,round,b,minute,b==plan->now,h24,fb.offset,0);
  } else {
    // When only one appointment remains use the second slot for vitals.
    glance_vitals(ctx,cx,y2+1,round,can_peek());
  }
  unsigned wait=fa.wait;
  if (!wait || (fb.wait && fb.wait<wait)) wait=fb.wait;
  title_update(wait,true);
}
#endif
