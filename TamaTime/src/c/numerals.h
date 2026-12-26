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

static void numeral(GContext *ctx, int digit, int x, int y, int w, int h) {
  for (int row = 0; row < 10; row++) {
    unsigned mask = digits[digit][row];
    int i = 0;
    while (i < 6) {
      if (!(mask & (32 >> i))) { i++; continue; }
      int start = i++;
      while (i < 6 && (mask & (32 >> i))) ++i;
      graphics_fill_rect(ctx, GRect(x + start*w, y + row*h, (i-start)*w, h), 0, GCornerNone);
    }
  }
}

#endif
