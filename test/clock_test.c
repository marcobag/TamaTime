#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "../TamaTime/src/c/dial_layout.h"
#include "../TamaTime/src/c/plates.h"

enum { GCornerNone, GCornersAll, GColorWhite, Accent };
typedef uint8_t GColor;
typedef struct { int x,y,w,h; } Rect;
#define GRect(x,y,w,h) ((Rect){(x),(y),(w),(h)})
typedef struct {
  int width, first, limit, right, top, bottom;
  bool round, main;
  GColor ink, pixels[70][260];
} GContext;

static void graphics_context_set_fill_color(GContext *ctx,GColor ink) {
  ctx->ink=ink;
  if (ink==Accent) ctx->main=false; // HH and MM have been drawn.
}

static void graphics_fill_rect(GContext *ctx,Rect r,int radius,int corners) {
  assert((radius==0 && corners==GCornerNone) || (radius>0 && corners==GCornersAll));
  assert(r.w>0 && r.x>=0 && r.x+r.w<=ctx->width);
  assert(r.h>0 && r.y>=ctx->first && r.y+r.h<=ctx->limit);
  if (ctx->main) {
    if (r.x+r.w>ctx->right) ctx->right=r.x+r.w;
    if (r.y<ctx->top) ctx->top=r.y;
    if (r.y+r.h>ctx->bottom) ctx->bottom=r.y+r.h;
  }
  for (int y=r.y;y<r.y+r.h;y++) for (int x=r.x;x<r.x+r.w;x++) {
    if (ctx->round) {
      int dx=2*x+1-ctx->width,dy=2*y+1-ctx->width;
      assert(dx*dx+dy*dy<=ctx->width*ctx->width);
    }
    assert(!ctx->pixels[y-ctx->first][x]);
    ctx->pixels[y-ctx->first][x]=ctx->ink;
  }
}

#include "../TamaTime/src/c/numerals.h"

// Read each painted cell back against the source masks, independent of the
// renderer's span packing. The clock baseline comes from the actual minutes.
static void glyph(const GContext *ctx,int x,int y,int w,int h,
                  const uint8_t *rows,int n,GColor ink) {
  assert(x>=0 && x+6*w<=ctx->width && y>=ctx->top && y+n*h<=ctx->bottom);
  for (int i=0;i<n;i++) for (int j=0;j<6;j++) {
    GColor pixel=ctx->pixels[y-ctx->first+i*h+h/2][x+j*w+w/2];
    assert(pixel==((rows[i] & (32>>j)) ? ink : 0));
  }
}

static void check(int width,int y,int sx,int sy,int hour,int sec,bool h24,bool zero,bool seconds) {
  GContext ctx={.width=width,.first=y,.limit=y+10*sy,.top=260,.main=true,
                .round=width==180 || width==260};
  struct tm t={.tm_hour=hour,.tm_min=58,.tm_sec=sec};
  dial_clock(&ctx,&t,width/2,y,sx,sy,h24,zero,seconds,Accent);
  bool shown=seconds && (h24 || sy>=2);
  int value=h24 ? hour : hour%12 ? hour%12 : 12;
  bool skip=value<10 && !zero;
  int w=(shown || !h24) && sx==6 ? 5 : sx;
  int h=(ctx.bottom-ctx.top)/10;
  int left=ctx.right-(skip?23:30)*w;
  if (!skip) glyph(&ctx,left,ctx.top,w,h,digits[value/10],10,GColorWhite);
  glyph(&ctx,ctx.right-23*w,ctx.top,w,h,digits[value%10],10,GColorWhite);
  glyph(&ctx,ctx.right-13*w,ctx.top,w,h,digits[5],10,GColorWhite);
  glyph(&ctx,ctx.right-6*w,ctx.top,w,h,digits[8],10,GColorWhite);

  int unit=sx==4 || sy<4 ? 1 : 2;
  int x=ctx.right+(unit==1?4:6), next=x+6*unit+2;
  int end=shown || !h24 ? next+6*unit : ctx.right;
  assert(left+end==width || left+end==width+1);
  if (shown) {
    assert(unit<w && unit<=h);
    glyph(&ctx,x,ctx.bottom-10*unit,unit,unit,digits[sec/10],10,Accent);
    glyph(&ctx,next,ctx.bottom-10*unit,unit,unit,digits[sec%10],10,Accent);
  }
  if (!h24) {
    const uint8_t am[]={30,51,51,63,51,51,51},pm[]={62,51,51,62,48,48,48};
    const uint8_t m[]={33,51,63,45,33,33,33};
    int top=shown ? ctx.bottom-19*unit : (ctx.top+ctx.bottom-7*unit)/2;
    glyph(&ctx,x,top,unit,unit,hour<12?am:pm,7,GColorWhite);
    glyph(&ctx,next,top,unit,unit,m,7,GColorWhite);
  }
  for (int row=0;row<sy*10;row++) for (int col=ctx.right;col<width;col++) {
    if (!ctx.pixels[row][col]) continue;
    assert(col>=x && col<end);
    if (ctx.pixels[row][col]==Accent) assert(shown);
    else assert(!h24);
  }
}

static void variants(int width,int y,int sx,int sy) {
  const int hours[]={0,8,12,20,23};
  for (unsigned i=0;i<sizeof(hours)/sizeof(hours[0]);i++)
    for (int flags=0;flags<8;flags++)
      check(width,y,sx,sy,hours[i],i%2?7:59,flags&1,flags&2,flags&4);
}

int main(void) {
  for (int large=0;large<2;large++) {
    variants(144,26,4,large?4:5);
    variants(180,34,4,large?4:5);
    for (int round=0;round<2;round++) {
      int width=round?260:200;
      OriginalLayout o=original_layout[2*round+large];
      variants(width,o.clock_y,o.sx,o.sy);
      int prev_y=-1,prev_sy=-1;
      for (int height=1;height<=(round?260:228);height++) {
        DialLayout g=dial_layout(round,height,large);
        if (!g.sy || (g.clock_y==prev_y && g.sy==prev_sy)) continue;
        variants(width,g.clock_y,g.sx,g.sy);
        prev_y=g.clock_y;
        prev_sy=g.sy;
      }
    }
  }
  puts("Clock pixels, inline seconds, AM/PM, leading zeros and round edges OK");
  return 0;
}
