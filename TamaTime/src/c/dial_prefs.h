#ifndef BEEPLET_DIAL_PREFS_H
#define BEEPLET_DIAL_PREFS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

// Configuration only, never appended to a minute request. Zero is the 4.1
// default. Field order must match the phone's configuration.dial table.
typedef struct {
  uint8_t battery, date, format, accent, info, disconnect;
  bool leading_zero, pet_vibe, english, disconnect_vibe, hourly, quiet_icon, low_power;
} DialPrefs;

static inline DialPrefs dial_unpack(uint32_t bits) {
  DialPrefs d = {
    .battery=bits&3, .date=(bits>>2)&7, .format=(bits>>5)&3, .leading_zero=!(bits&(1u<<7)),
    .accent=(bits>>8)&7, .info=(bits>>11)&3, .pet_vibe=!(bits&(1u<<13)),
    .english=!!(bits&(1u<<14)), .disconnect=(bits>>15)&3, .disconnect_vibe=!!(bits&(1u<<17)),
    .hourly=!!(bits&(1u<<18)), .quiet_icon=!!(bits&(1u<<19)), .low_power=!!(bits&(1u<<20))
  };
  if (d.format > 2) d.format=0;
  if (d.accent > 5) d.accent=0;
  if (d.disconnect > 2) d.disconnect=0;
  return d;
}

static inline bool dial_seconds(DialPrefs d, bool requested, int charge, bool external) {
  return requested && (!d.low_power || external || charge>20);
}
static inline bool dial_24h(DialPrefs d, bool system24) {
  return d.format==0 ? system24 : d.format==1;
}
static inline bool dial_hour_signal(DialPrefs d, int previous, int minute, bool focused, bool quiet) {
  return d.hourly && previous==59 && minute==0 && focused && !quiet;
}

static inline void dial_date(char *text, size_t capacity, DialPrefs d, const struct tm *tm) {
  static const char *const days[2][7] = {
    {"DOM","LUN","MAR","MER","GIO","VEN","SAB"},{"SUN","MON","TUE","WED","THU","FRI","SAT"}
  };
  static const char *const months[2][12] = {
    {"GEN","FEB","MAR","APR","MAG","GIU","LUG","AGO","SET","OTT","NOV","DIC"},
    {"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"}
  };
  if (!capacity) return;
  text[0]=0;
  if (tm->tm_wday<0 || tm->tm_wday>=7 || tm->tm_mon<0 || tm->tm_mon>=12) return;
  const char *w=days[d.english][tm->tm_wday], *m=months[d.english][tm->tm_mon];
  int day=tm->tm_mday, month=tm->tm_mon+1;
  switch (d.date) {
    case 0: snprintf(text,capacity,"%s %d %s",w,day,m); break;
    case 1: snprintf(text,capacity,"%d %s",day,m); break;
    case 2: snprintf(text,capacity,"%s %d",w,day); break;
    case 3: snprintf(text,capacity,"%02d/%02d",day,month); break;
    case 4: snprintf(text,capacity,"%02d/%02d",month,day); break;
    case 6: snprintf(text,capacity,"%s %02d/%02d",w,day,month); break;
    case 7: snprintf(text,capacity,"%02d.%02d.%02d",day,month,tm->tm_year%100); break;
    default: break;
  }
}
#endif
