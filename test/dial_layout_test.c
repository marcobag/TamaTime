#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

#include "../TamaTime/src/c/dial_layout.h"
#include "../TamaTime/src/c/plates.h"

enum { GCornerNone, GColorWhite=1, GColorBlack=2, SIDE = 260 };
typedef struct { int x, y, w, h; } Rect;
#define GRect(x,y,w,h) ((Rect){(x),(y),(w),(h)})
typedef struct {
  unsigned char pixels[SIDE][SIDE];
  int color, fills;
} GContext;

static void graphics_context_set_fill_color(GContext *ctx, int color) {
  ctx->color = color;
}

static void graphics_fill_rect(GContext *ctx, Rect r, int radius, int corners) {
  assert(radius == 0 && corners == GCornerNone);
  assert(r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0);
  assert(r.x+r.w <= SIDE && r.y+r.h <= SIDE);
  ++ctx->fills;
  for (int y=r.y; y<r.y+r.h; ++y)
    for (int x=r.x; x<r.x+r.w; ++x) ctx->pixels[y][x] = ctx->color;
}

#include "../TamaTime/src/c/lcd_runs.h"

static bool solid(bool lcd[16][32], int x, int y, int scale) {
  return x>=0 && y>=0 && x<32*scale && y<16*scale && lcd[y/scale][x/scale];
}

static void raster(int scale, bool outline, bool inverse, int pattern) {
  bool lcd[16][32];
  for (int y=0; y<16; y++) for (int x=0; x<32; x++) {
    switch (pattern) {
      case 0: lcd[y][x]=false; break;
      case 1: lcd[y][x]=true; break;
      case 2: lcd[y][x]=((x+y)%2)==0; break;
      case 3: lcd[y][x]=(x==0 || x==31) && (y==0 || y==15); break;
      default: lcd[y][x]=(x*11+y*7)%23<18; break;
    }
  }
  GContext ctx={0};
  if (inverse) lcd_draw_cells(&ctx,lcd,9,13,scale,outline,true);
  else lcd_draw_runs(&ctx,lcd,9,13,scale,outline);
  int passes=outline?2:1;
  assert(ctx.fills<=16*16*passes);
  if (pattern==0) assert(ctx.fills==0);
  if (pattern==1) assert(ctx.fills==16*passes);
  if (pattern==2) assert(ctx.fills==16*16*passes);

  // Compare every pixel to independent 1px dilation of the full LCD mask.
  for (int y=-2; y<16*scale+2; ++y) for (int x=-2; x<32*scale+2; ++x) {
    int expected=0;
    if (solid(lcd,x,y,scale)) expected=inverse?GColorWhite:GColorBlack;
    else if (outline) {
      for (int dy=-1; dy<=1; ++dy) for (int dx=-1; dx<=1; ++dx)
        if (solid(lcd,x+dx,y+dy,scale)) expected=inverse?GColorBlack:GColorWhite;
    }
    assert(ctx.pixels[y+13][x+9]==expected);
  }
}

// Coordinates are relative to the horizontal centre and physical screen top.
// Check the outermost pixel centres in doubled units to avoid rounding.
static void fits(bool round, int height, int half, int top, int rows) {
  assert(top>=0 && rows>0 && top+rows<=height);
  assert(half>0 && half<=(round?130:100));
  if (!round) return;
  int dx=2*half-1, first=2*top+1-260, last=2*(top+rows)-1-260;
  assert(dx*dx+first*first<=260*260);
  assert(dx*dx+last*last<=260*260);
}

static void check_original(bool round, bool large) {
  int height=round?260:228;
  OriginalLayout g=original_layout[2*round+large];
  assert(g.scale>=(large?6:5) && g.sx>=5 && g.sy>=4);
  fits(round,height,15*g.sx,g.clock_y,10*g.sy);
  fits(round,height,90,g.clock_y,10*g.sy); // 12h and seconds column
  int top=g.cy-8*g.scale, bottom=g.cy+8*g.scale;
  fits(round,height,16*g.scale,top,16*g.scale);
  assert(g.clock_y+10*g.sy<=top-29);
  assert(g.pitch>=28);
  fits(round,height,3*g.pitch/2+14,top-29,28);
  fits(round,height,3*g.pitch/2+14,bottom+1,28);
}

static void check_scene(bool round, bool large, int height) {
  DialLayout g=dial_layout(round,height,large);
  if (height==(round?260:228)) {
    assert(g.scale>=5+round+large && g.sx>=5 && g.sy>=4);
    assert(g.header>=0 && g.footer>=0);
  }
  if (height>=110) assert(g.scale>=2);
  if (g.header>=0) assert(g.header+22<=g.clock_y);
  if (g.sy) fits(round,height,15*g.sx,g.clock_y,10*g.sy);
  if (!g.scale) return;
  assert(g.clock_y+10*g.sy<=g.panel_y);
  assert(g.panel_y+g.height<=height);
  assert(g.half>=16*g.scale+1 && g.lcd_y>=g.panel_y+1);
  assert(g.lcd_y+16*g.scale+1<=g.panel_y+g.height);
  fits(round,height,16*g.scale+1,g.lcd_y-1,16*g.scale+2);
  if (g.footer>=0) {
    assert(g.panel_y+g.height<=g.footer);
    assert(g.footer+24<=height);
  }
}

int main(void) {
  for (int scale=2; scale<=7; scale++)
    for (int outline=0; outline<2; outline++)
      for (int inverse=0; inverse<=outline; inverse++)
        for (int pattern=0; pattern<5; pattern++) raster(scale,outline,inverse,pattern);
  for (int round=0; round<2; ++round) for (int large=0; large<2; ++large) {
    check_original(round,large);
    for (int h=1; h<=(round?260:228); ++h) check_scene(round,large,h);
  }
  puts("LCD pixels, outline, fill counts, circular margins and reduced heights OK");
  return 0;
}
