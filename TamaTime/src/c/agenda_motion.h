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

static inline unsigned title_start(int first) {
  return 700+(first>0 ? title_duration(first,true)+650 : 0);
}

static inline unsigned detail_duration(int a,int b) {
  unsigned end=(b>0 ? title_start(a)+title_duration(b,true) : 700+title_duration(a,true))+950;
  return end<5000 ? 5000 : end;
}

// A normal dial repeats with a rest at each end. The expanded view reads
// one title at a time, then holds both final words until it closes.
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
#endif
