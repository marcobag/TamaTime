#ifndef BEEPLET_LCD_RUNS_H
#define BEEPLET_LCD_RUNS_H

// Keep all 32 x 16 cells at integer scale, even at the edges. Coalescing
// adjacent pixels saves draw calls. Outline the union, never the seams.
static void lcd_draw_cells(GContext *ctx, bool lcd[16][32], int x, int y, int scale,
                           bool outline, bool inverse) {
  for (int pad = outline ? 1 : 0; pad >= 0; --pad) {
    graphics_context_set_fill_color(ctx, (pad != inverse) ? GColorWhite : GColorBlack);
    for (int row = 0; row < 16; ++row) {
      int col = 0;
      while (col < 32) {
        if (!lcd[row][col]) { ++col; continue; }
        int start = col++;
        while (col < 32 && lcd[row][col]) ++col;
        graphics_fill_rect(ctx, GRect(x + start * scale - pad, y + row * scale - pad,
                                      (col - start) * scale + 2 * pad, scale + 2 * pad),
                           0, GCornerNone);
      }
    }
  }
}

static void lcd_draw_runs(GContext *ctx, bool lcd[16][32], int x, int y, int scale, bool outline) {
  lcd_draw_cells(ctx,lcd,x,y,scale,outline,false);
}

#endif
