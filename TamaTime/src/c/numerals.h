#ifndef BEEPLET_NUMERALS_H
#define BEEPLET_NUMERALS_H

// A small, hand-set 6 x 10 clock. Each row is a six-bit mask, MSB first.
// Render whole horizontal spans, keeping the dial independent of LCD scale.
static const uint8_t digits[10][10] = {
  {30,63,51,51,51,51,51,51,63,30},
  { 6,14,30, 6, 6, 6, 6, 6,31,31},
  {30,63,51, 3, 7,14,28,56,63,63},
  {62,63, 3, 3,30,31, 3, 3,63,62},
  { 7,15,27,51,51,51,63,63, 3, 3},
  {63,63,48,48,62,63, 3,51,63,30},
  {30,63,48,48,62,63,51,51,63,30},
  {63,63, 3, 7, 6,14,12,12,24,24},
  {30,63,51,51,30,63,51,51,63,30},
  {30,63,51,51,63,31, 3, 3,63,30}
};

static void clock_glyph(GContext *ctx, const uint8_t *rows, int height, int x, int y, int w, int h) {
  for (int row = 0; row < height; row++) {
    unsigned mask = rows[row];
    int i = 0;
    while (i < 6) {
      if (!(mask & (32 >> i))) { i++; continue; }
      int start = i++;
      while (i < 6 && (mask & (32 >> i))) ++i;
      graphics_fill_rect(ctx, GRect(x + start*w, y + row*h, (i-start)*w, h), 0, GCornerNone);
    }
  }
}

static void numeral(GContext *ctx, int digit, int x, int y, int w, int h) {
  clock_glyph(ctx,digits[digit],10,x,y,w,h);
}

// One clock for all sizes and styles. Reserve the entire side column before
// centering, including the case where a single-digit hour drops its zero.
static void dial_clock(GContext *ctx,const struct tm *tm,int cx,int y,int cw,int ch,
                       bool h24,bool leading_zero,bool seconds,GColor accent) {
  static const uint8_t letters[][7]={
    {30,51,51,63,51,51,51}, // A
    {62,51,51,62,48,48,48}, // P
    {33,51,63,45,33,33,33}  // M
  };
  const int hour=h24 ? tm->tm_hour : (tm->tm_hour+11)%12+1;
  const bool skip=hour<10 && !leading_zero;
  // A system overlay can leave just a single 10 px line.
  if (!h24 && ch<2) seconds=false;
  const bool side=seconds || !h24;
  const bool compact=cw==4;
  const int unit=compact || ch<4 ? 1 : 2;
  const int gap=unit==1 ? 4 : 6;
  if (side && cw>5) cw=5;
  if (side && ch>6) { y+=5*(ch-6); ch=6; }
  const int extra=side ? gap+12*unit+2 : 0;
  const int dial=cx-extra/2-(skip ? 7*cw/2 : 0);
  graphics_context_set_fill_color(ctx,GColorWhite);
  if (!skip) numeral(ctx,hour/10,dial-15*cw,y,cw,ch);
  numeral(ctx,hour%10,dial-8*cw,y,cw,ch);
  numeral(ctx,tm->tm_min/10,dial+2*cw,y,cw,ch);
  numeral(ctx,tm->tm_min%10,dial+9*cw,y,cw,ch);
  graphics_context_set_fill_color(ctx,accent);
  for (int i=0;i<2;i++)
    graphics_fill_rect(ctx,GRect(dial-cw+1,y+(2+4*i)*ch,2*cw-2,2*ch-1),compact?1:2,GCornersAll);
  if (!side) return;

  const int x=dial+15*cw+gap, right=x+6*unit+2;
  const int bottom=y+10*ch;
  if (seconds) {
    numeral(ctx,tm->tm_sec/10,x,bottom-10*unit,unit,unit);
    numeral(ctx,tm->tm_sec%10,right,bottom-10*unit,unit,unit);
  }
  if (!h24) {
    const int top=seconds ? bottom-19*unit : y+(10*ch-7*unit)/2;
    graphics_context_set_fill_color(ctx,GColorWhite);
    clock_glyph(ctx,letters[tm->tm_hour>=12],7,x,top,unit,unit);
    clock_glyph(ctx,letters[2],7,right,top,unit,unit);
  }
}

#endif
