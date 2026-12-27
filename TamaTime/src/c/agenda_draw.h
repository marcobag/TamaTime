#ifndef BEEPLET_AGENDA_DRAW_H
#define BEEPLET_AGENDA_DRAW_H
#include "agenda_motion.h"
#include "agenda_view.h"

// Cache widths by slot, never a second copy of an event name. Ordinary
// cache confirmations preserve the reading position on minute boundaries.
static uint16_t s_title_width[DAY_MAX_ROWS][2];
static int s_title_slot=-1;
static uint32_t s_title_epoch, s_reading_elapsed;
static unsigned s_reading_wait;
static AppTimer *s_title_timer;
static AgendaLabel s_agenda_labels[2];
static unsigned s_reading_rows;
static int s_label_minute=-1;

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
  s_reading_rows=0;
  s_label_minute=-1;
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
  if (expanded && !offset && w>width) {
    // At rest use the system's ellipsis rather than a cut-off glyph.
    graphics_draw_text(ctx,event->title,title_font(true),GRect(x,y,width,h),
                       GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft,NULL);
    return;
  }
  graphics_draw_text(ctx,event->title,title_font(expanded),GRect(x-offset,y,w+4,h),
                     GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft,NULL);
  if (offset>0) block(ctx,0,y+2,x,h-1,GColorBlack);
  if (w+4>width) block(ctx,x+width,y+2,right-x-width,h-1,GColorBlack);
}

static GColor agenda_ink(const DayEvent *event) {
  return event->color==0 ? GColorFromHEX(0x55AAFF) : event->color==1 ? GColorFromHEX(0xFFAA55) :
    event->color==2 ? GColorFromHEX(0xAAAAFF) : GColorLightGray;
}

static int reading_half(bool round) { return round ? 95 : 90; }

static int expanded_extra(const DayEvent *e,bool round) {
  if (!e) return 0;
  int overflow=title_width(e,true)-(2*reading_half(round)-9);
  return overflow>0 ? overflow : 0;
}

static unsigned prepare_reading(void) {
  reset_titles();
  s_reading_elapsed=0;
  if (!s_studio || !s_day.count) return 5000;
  time_t now=time(NULL);
  DayPlan p=agenda_today(localtime(&now));
  bool round=layer_get_bounds(s_dial).size.w==260;
  AgendaRows r=agenda_rows(&p);
  return detail_duration(expanded_extra(r.first,round),expanded_extra(r.second,round));
}

static void inline_event(GContext *ctx,int cx,int y,bool round,const DayPlan *plan,bool h24) {
  const DayEvent *event=dial_event(plan);
  const int half=reading_half(round), left=cx-half;
  const int clock_width=!plan->next?34:h24?46:65;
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

static int agenda_label_width(const char *text) {
  return graphics_text_layout_get_content_size(text,title_font(false),
      GRect(0,0,320,24),GTextOverflowModeTrailingEllipsis,GTextAlignmentLeft).w;
}

// Measure once per minute or data change. Keep the primary time intact
// even on a narrow 12-hour dial with a simultaneous-event count.
static AgendaLabel fit_agenda_label(const DayEvent *event,const DayEvent *previous,
                                    int minute,bool h24,unsigned more,int width) {
  AgendaLabel l=agenda_label(event,previous,minute,h24,more);
  l.clock_width=agenda_label_width(l.clock)+3;
  int available=width-l.clock_width-5;
  if (*l.note && agenda_label_width(l.note)+3>available) {
    if (event->start<=minute && event->end-minute<60)
      snprintf(l.note,sizeof(l.note),"%d min",event->end-minute);
    else if (previous && event->start<previous->end)
      snprintf(l.note,sizeof(l.note),"Conflitto");
    if (agenda_label_width(l.note)+3>available) *l.note=0;
  }
  return l;
}

static void expanded_row(GContext *ctx,int cx,int y,bool round,const DayEvent *event,
                         int minute,const AgendaLabel *l,int offset) {
  int half=reading_half(round),left=cx-half,x=left+9,width=2*half-9;
  GColor ink=agenda_ink(event);
  draw_title(ctx,event,x,y+18,width,2*cx,true,offset);
  block(ctx,left,y+6,3,38,ink);
  label(ctx,l->clock,ink,GRect(x,y,l->clock_width,22),GTextAlignmentLeft);
  int gap=l->clock_width+5;
  if (*l->note)
    label(ctx,l->note,GColorLightGray,GRect(x+gap,y,width-gap,22),GTextAlignmentRight);
  if (event->start<=minute) {
    int w=(minute-event->start)*width/(event->end-event->start);
    block(ctx,x,y+50,width,2,GColorDarkGray);
    if (w) block(ctx,x,y+50,w,2,ink);
  }
}

static void agenda_draw(GContext *ctx,int cx,int top,const struct tm *tm,
                        const DayPlan *plan,bool round,bool large,bool h24,bool seconds,GColor tint,
                        bool expanded) {
  // The compact line follows the clock. The two expanded rows use the
  // full safe area between the clock and any permitted bottom alert.
  const int compact_y=round?(large?59:73):(large?63:80);
  const int y=top+(expanded?(round || !large?85:79):compact_y);
  const int start=top+(round?33:large?24:27);
  const int cw=round ? (!large && (seconds || !h24)?4:5) : large?5:6;
  const int ch=round?(large?3:4):(large?4:5);
  // On Round 2 the mask for the compact title touches the bottom of the
  // numerals. Paint those last so the entire clock stays unchanged.
  if (!expanded) inline_event(ctx,cx,y,round,plan,h24);
  dial_clock(ctx,tm,cx,start,cw,ch,h24,s_prefs.leading_zero,seconds,tint);
  if (!expanded) return;
  const int minute=tm->tm_hour*60+tm->tm_min;
  AgendaRows r=agenda_rows(plan);
  const DayEvent *a=r.first,*b=r.second;
  unsigned key=(a-s_day.events+1)*4+(b?b-s_day.events+1:0);
  if (s_reading_rows!=key) {
    // A minute boundary can change the visible pair while the wrist is
    // raised. Never carry the previous title's offset into a new one.
    cancel_timer(&s_title_timer);
    s_reading_rows=key;
    s_reading_elapsed=s_reading_wait=0;
    s_label_minute=-1;
  }
  if (s_label_minute!=minute) {
    int width=2*reading_half(round)-9;
    s_agenda_labels[0]=fit_agenda_label(a,NULL,minute,h24,r.first_more,width);
    if (b) s_agenda_labels[1]=fit_agenda_label(b,a,minute,h24,r.second_more,width);
    s_label_minute=minute;
  }
  AgendaFrame f=reading_frame(expanded_extra(a,round),expanded_extra(b,round),
                              s_reading_elapsed,saving_power()?450:135);
  expanded_row(ctx,cx,y,round,a,minute,&s_agenda_labels[0],f.first);
  int y2=top+(round?158:150);
  if (b) {
    expanded_row(ctx,cx,y2,round,b,minute,&s_agenda_labels[1],f.second);
  } else {
    // When only one appointment remains use the second slot for vitals.
    glance_vitals(ctx,cx,y2+1,round,can_peek());
  }
  title_update(f.wait,true);
}
#endif
