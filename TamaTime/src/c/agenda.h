#ifndef BEEPLET_AGENDA_H
#define BEEPLET_AGENDA_H

// At most three local appointments in volatile memory. The phone packs
// civil minutes and the local date. No titles in persistent state or logs.
enum { DAY_TITLE_BYTES=63, DAY_MAX_ROWS=3, DAY_MAX_BYTES=6+DAY_MAX_ROWS*(6+DAY_TITLE_BYTES) };
typedef struct {
  uint16_t start,end;
  uint8_t color,extra;
  char title[DAY_TITLE_BYTES+1];
} DayEvent;
typedef struct { const DayEvent *now,*next,*after; int simultaneous; } DayPlan;
typedef struct {
  time_t sampled;
  uint8_t year,month,day,count,ttl;
  DayEvent events[DAY_MAX_ROWS];
} DayAgenda;

static DayAgenda s_day;

static void agenda_clear(void) {
  memset(&s_day,0,sizeof(s_day));
}

static bool agenda_valid(time_t now) {
  return s_day.count && now>=s_day.sampled && now-s_day.sampled<s_day.ttl;
}

static bool valid_name(const uint8_t *p,int n) {
  for (int i=0;i<n;++i) {
    unsigned a=p[i];
    if (a<32 || a==127) return false;
    if (a<128) continue;
    if (a<194 || a>239 || ++i>=n || (p[i]&192)!=128) return false;
    if (a>=224) {
      if ((a==224 && p[i]<160) || (a==237 && p[i]>=160)) return false;
      if (++i>=n || (p[i]&192)!=128) return false;
    }
  }
  return true;
}

static bool agenda_read(const uint8_t *p,size_t n,time_t now) {
  // A short confirmation is valid only for a cache we still have.
  if (n==2 && p[0]==2 && p[1] && p[1]<=125 && agenda_valid(now)) {
    s_day.sampled=now;
    s_day.ttl=p[1];
    return true;
  }
  agenda_clear();
  if (n==1 && !p[0]) return true;
  if (n<6 || n>DAY_MAX_BYTES || p[0]!=1 || !p[1] || p[1]>125 || !p[3] || p[3]>12 ||
      !p[4] || p[4]>31 || !p[5] || p[5]>DAY_MAX_ROWS) return false;
  size_t offset=6;
  for (int i=0;i<p[5];i++) {
    if (offset+6>n) goto invalid;
    DayEvent *e=&s_day.events[i];
    e->start=p[offset]|p[offset+1]<<8;
    e->end=p[offset+2]|p[offset+3]<<8;
    e->color=p[offset+4]>>6;
    unsigned len=p[offset+4]&DAY_TITLE_BYTES;
    e->extra=p[offset+5];
    offset+=6;
    if (e->start>=1440 || e->end<=e->start || e->end>=2880 || e->extra>99 ||
        !len || len>=sizeof(e->title) || offset+len>n || !valid_name(p+offset,len)) goto invalid;
    memcpy(e->title,p+offset,len);
    offset+=len;
  }
  if (offset!=n) goto invalid;
  s_day.sampled=now;
  s_day.ttl=p[1];
  s_day.year=p[2];
  s_day.month=p[3];
  s_day.day=p[4];
  s_day.count=p[5];
  return true;
invalid:
  agenda_clear();
  return false;
}

static DayPlan agenda_today(const struct tm *tm) {
  DayPlan plan={0};
  if (!agenda_valid(time(NULL)) || tm->tm_year!=s_day.year+100 ||
      tm->tm_mon+1!=s_day.month || tm->tm_mday!=s_day.day) return plan;
  int minute=tm->tm_hour*60+tm->tm_min;
  for (int i=0;i<s_day.count;i++) {
    const DayEvent *e=&s_day.events[i];
    if (e->end<=minute) continue;
    if (e->start<=minute) {
      if (!plan.now || e->start>plan.now->start) plan.now=e;
    } else if (!plan.next || e->start<plan.next->start) {
      plan.after=plan.next;
      plan.next=e;
      plan.simultaneous=e->extra;
    } else if (!plan.after || e->start<plan.after->start) plan.after=e;
  }
  return plan;
}
#endif
