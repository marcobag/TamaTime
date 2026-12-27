#ifndef BEEPLET_AGENDA_VIEW_H
#define BEEPLET_AGENDA_VIEW_H

// Different jobs: anticipate the next start on the dial, read the day's
// remaining appointments in order on a gesture.
typedef struct {
  const DayEvent *first, *second;
  unsigned first_more, second_more;
} AgendaRows;

static inline const DayEvent *dial_event(const DayPlan *p) {
  return p->next ? p->next : p->now;
}

static inline AgendaRows agenda_rows(const DayPlan *p) {
  AgendaRows r = {p->now ? p->now : p->next, p->now ? p->next : p->after, 0, 0};
  if (p->now) r.second_more=p->simultaneous;
  else r.first_more=p->simultaneous;
  // The compact count includes an appointment the full view can now show.
  if (p->next && p->after && !p->now) {
    if (p->next->start!=p->after->start) r.second_more=p->after->extra;
    else if (r.first_more) --r.first_more;
  }
  return r;
}

typedef struct {
  char clock[28], note[24];
  int clock_width;
} AgendaLabel;

static inline void agenda_time(char *out,size_t cap,int minute,bool h24) {
  int m=minute%1440;
  if (h24) snprintf(out,cap,"%02d:%02d",m/60,m%60);
  else snprintf(out,cap,"%d:%02d %s",(m/60+11)%12+1,m%60,m<720?"AM":"PM");
}

// A countdown is useful close to a start. Further out, show the booked
// time range. A conflict or a back-to-back start takes precedence.
static inline AgendaLabel agenda_label(const DayEvent *event,const DayEvent *previous,
                                      int minute,bool h24,unsigned more) {
  AgendaLabel l={0};
  char start[12],end[12];
  agenda_time(end,sizeof(end),event->end,h24);
  if (event->start<=minute) {
    int left=event->end-minute;
    snprintf(l.clock,sizeof(l.clock),"Ora (%s)",end);
    if (left==1) snprintf(l.note,sizeof(l.note),"1 min");
    else if (left<60) snprintf(l.note,sizeof(l.note),"altri %d min",left);
    else if (left%60) snprintf(l.note,sizeof(l.note),"%d h %02d min",left/60,left%60);
    else snprintf(l.note,sizeof(l.note),"%d h",left/60);
    return l;
  }
  agenda_time(start,sizeof(start),event->start,h24);
  if (previous && event->start<previous->end)
    snprintf(l.note,sizeof(l.note),"Si sovrappone");
  else if (previous && event->start==previous->end)
    snprintf(l.note,sizeof(l.note),"A seguire");
  else if (event->start-minute<=60)
    snprintf(l.note,sizeof(l.note),"tra %d min",event->start-minute);
  if (more) snprintf(l.clock,sizeof(l.clock),"%s  +%u",start,more);
  else if (*l.note || event->end>=1440) snprintf(l.clock,sizeof(l.clock),"%s",start);
  else snprintf(l.clock,sizeof(l.clock),"%s - %s",start,end);
  return l;
}

#endif
