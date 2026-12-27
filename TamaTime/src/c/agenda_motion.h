#ifndef BEEPLET_AGENDA_MOTION_H
#define BEEPLET_AGENDA_MOTION_H

// A wait of zero means that the title is stationary and needs no timer.
typedef struct { int offset; unsigned wait; } TitleFrame;
static inline unsigned title_duration(int overflow,bool detail) {
  if (overflow<=0) return 0;
  unsigned ms=overflow*(detail?19:36);
  if (detail && ms>5000) return 5000;
  return ms<1100 ? 1100 : ms;
}

enum { READING_LEAD=900, READING_GAP=900, READING_END=950 };

static inline unsigned title_start(int first) {
  return READING_LEAD+(first>0 ? title_duration(first,true)+READING_GAP : 0);
}

static inline unsigned detail_duration(int a,int b) {
  unsigned end=(b>0 ? title_start(a)+title_duration(b,true) : READING_LEAD+title_duration(a,true))+READING_END;
  return end<5000 ? 5000 : end;
}

// A normal dial repeats with a rest at each end. The expanded view reads
// one title at a time.
static inline TitleFrame title_frame(int extra,uint32_t elapsed,bool detail,
                                     unsigned start,unsigned step) {
  if (extra<=0) return (TitleFrame){0,0};
  unsigned duration=title_duration(extra,detail);
  unsigned cycle=start+duration+1600;
  if (!detail) elapsed%=cycle;
  if (elapsed<start) return (TitleFrame){0,start-elapsed};
  if (elapsed>=start+duration) return (TitleFrame){extra,detail?0:cycle-elapsed};
  unsigned t=elapsed-start;
  // Do not request more frames than the number of pixels available.
  unsigned per_pixel=(duration+extra-1)/extra;
  if (step<per_pixel) step=per_pixel;
  if (step>duration-t) step=duration-t;
  return (TitleFrame){(int)((extra*t)/duration),step};
}

typedef struct { int first, second; unsigned wait; } AgendaFrame;

static inline AgendaFrame reading_frame(int a,int b,uint32_t elapsed,unsigned step) {
  TitleFrame x=title_frame(a,elapsed,true,READING_LEAD,step);
  TitleFrame y=title_frame(b,elapsed,true,title_start(a),step);
  // Restore a recognizable beginning before the next row starts moving,
  // using its existing wake-up. Never leave just a suffix above that row.
  if (b>0 && elapsed>=title_start(a)) x.offset=0;
  unsigned wait=x.wait;
  if (!wait || (y.wait && y.wait<wait)) wait=y.wait;
  return (AgendaFrame){x.offset,y.offset,wait};
}
#endif
