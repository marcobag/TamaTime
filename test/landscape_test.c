// cc -std=c99 -Wall -Wextra -Werror -pedantic test/landscape_test.c -o /tmp/beeplet-landscape
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// Model Pebble's two bits per channel. Compare final pixels, so a change
// hidden under another layer or rounded to the same colour does not count.
typedef uint32_t GColor;
#define GColorFromHEX(rgb) ((GColor)(rgb) & 0xC0C0C0u)
#define GColorBlack GColorFromHEX(0)
#define GColorWhite GColorFromHEX(0xFFFFFF)
enum { GCornerNone, GCornersAll=15, MAX_W=238, MAX_H=123 };
typedef struct { int x,y,w,h; } Rect;
#define GRect(x,y,w,h) ((Rect){(x),(y),(w),(h)})
typedef struct { GColor pixel[MAX_H][MAX_W]; } Image;
typedef struct { Rect panel; Image *image; unsigned fills; GColor color; } GContext;
static unsigned max_fills;

static void graphics_context_set_fill_color(GContext *ctx, GColor color) {
  ctx->color=color;
}

static void graphics_fill_rect(GContext *ctx, Rect r, int radius, int corners) {
  (void)radius; (void)corners;
  const Rect p=ctx->panel;
  assert(r.w>=0 && r.h>=0 && r.x>=p.x && r.y>=p.y);
  assert(r.x+r.w<=p.x+p.w && r.y+r.h<=p.y+p.h);
  ++ctx->fills;
  if (!ctx->image) return;
  for (int y=r.y; y<r.y+r.h; ++y)
    for (int x=r.x; x<r.x+r.w; ++x)
      ctx->image->pixel[y-p.y][x-p.x]=ctx->color;
}

static void block(GContext *ctx, int x, int y, int w, int h, GColor c) {
  graphics_context_set_fill_color(ctx,c);
  graphics_fill_rect(ctx,GRect(x,y,w,h),0,GCornerNone);
}

static void glint(GContext *ctx, int x, int y, GColor c) {
  block(ctx,x-3,y,8,2,c);
  block(ctx,x,y-3,2,8,c);
}

#include "../TamaTime/src/c/landscape.h"
#include "../TamaTime/src/c/world_motion.h"

typedef struct { int cx, top, h, half; } Panel;
static const Panel screens[]={{100,106,94,93},{100,89,110,100},{130,97,108,106},{130,80,123,119}};
static bool lcd[16][32];

static bool draw_weather(Panel p, int month, int minute, uint8_t code, unsigned phase,
                         bool asleep, bool valid, unsigned rise, unsigned set,
                         uint8_t moon_and_wind, Image *image) {
  struct tm now={.tm_mon=month-1,.tm_mday=15,.tm_hour=minute/60,.tm_min=minute%60};
  uint8_t sky[]={code,rise&255,rise>>8,set&255,set>>8,moon_and_wind};
  GContext ctx={.panel=GRect(p.cx-p.half,p.top,2*p.half,p.h),.image=image};
  assert(p.h<=MAX_H && 2*p.half<=MAX_W);
  if (image) memset(image,0,sizeof(*image));
  bool night=landscape(&ctx,&now,p.cx,p.top,p.h,p.half,asleep,sky,valid,phase,lcd);
  assert(ctx.fills>0);
  if (ctx.fills>max_fills) max_fills=ctx.fills;
  return night;
}

static bool draw(Panel p, int month, int minute, uint8_t code, unsigned phase,
                 bool asleep, bool valid, unsigned rise, unsigned set, Image *image) {
  return draw_weather(p,month,minute,code,phase,asleep,valid,rise,set,4,image);
}

static void trees_in_wind(Panel p) {
  static Image calm, actual, breeze, strong;
  for (int month=1;month<=10;month+=3) {
    // At midday the outer edge of the left crown is clear of passing
    // particles. Even when the minute changes its neutral outline is fixed.
    int y=p.h-42, width=month==1 ? 25 : 15;
    draw(p,month,720,LW_CLEAR,0,false,true,360,1080,&calm);
    for (unsigned phase=0;phase<32;++phase) {
      draw_weather(p,month,720+phase,LW_CLEAR,phase,false,true,360,1080,phase&7,&actual);
      assert(!memcmp(calm.pixel[y],actual.pixel[y],width*sizeof(GColor)));
      draw_weather(p,month,720,LW_CLEAR,phase,false,false,360,1080,20,&actual);
      assert(!memcmp(calm.pixel[y],actual.pixel[y],width*sizeof(GColor)));
      draw_weather(p,month,720,LW_CLEAR,phase,false,true,360,1080,255,&actual);
      assert(!memcmp(calm.pixel[y],actual.pixel[y],width*sizeof(GColor)));
    }
    draw_weather(p,month,720,LW_CLEAR,0,false,true,360,1080,12,&breeze);
    draw_weather(p,month,720,LW_CLEAR,0,false,true,360,1080,20,&strong);
    assert(memcmp(calm.pixel[y],breeze.pixel[y],width*sizeof(GColor)));
    assert(memcmp(breeze.pixel[y],strong.pixel[y],width*sizeof(GColor)));
    draw_weather(p,month,720,LW_CLEAR,16,false,true,360,1080,12,&actual);
    assert(memcmp(breeze.pixel[y],actual.pixel[y],width*sizeof(GColor)));
    // A manually selected storm does not imply wind. An old phone's
    // moon-only value must be equivalent to an unrecognized wind code.
    draw(p,month,720,LW_STORM,0,false,true,360,1080,&calm);
    draw_weather(p,month,720,LW_STORM,0,false,true,360,1080,4|(19<<3),&actual);
    assert(!memcmp(&calm,&actual,sizeof(calm)));
    draw_weather(p,month,720,LW_STORM,0,false,true,360,1080,20,&strong);
    assert(memcmp(&calm,&strong,sizeof(calm)));
  }
}

static void wind_codes(void) {
  // Bearings describe the source, so an easterly blows towards the left.
  static const int x[]={0,-1,-2,-1,0,1,2,1};
  static const int depth[]={2,1,0,-1,-2,-1,0,1};
  for (int packed=0;packed<=255;packed++) {
    int code=packed>>3;
    LWFlow expired=lw_wind(packed,false), flow=lw_wind(packed,true);
    assert(!expired.strength && !expired.directed && !expired.x && !expired.depth);
    if (code<3 || code>18) {
      assert(!flow.directed && !flow.x && !flow.depth);
      assert(flow.strength==(code<3 ? code : 0));
    } else {
      int sector=(code-3)/2;
      assert(flow.directed && flow.strength==1+(code-3)%2);
      assert(flow.x==x[sector] && flow.depth==depth[sector]);
    }
  }
}

static void wind_pixels(Panel p) {
  // Compare whole bands over a cycle. A change to the trees alone cannot
  // satisfy the cloud or precipitation checks, even on the smallest panel.
  static Image east, west;
  for (int code=LW_CLEAR;code<=LW_STORM;code++) {
    int top=code==LW_CLEAR ? p.h-44 : code<=LW_CLOUD ? 0 : 28;
    int bottom=code==LW_CLEAR ? p.h-9 : code<=LW_CLOUD ? 20 : p.h-44;
    bool different=false;
    for (unsigned phase=0;phase<32;phase+=2) {
      draw_weather(p,1,720,code,phase,false,true,360,1080,4|(8<<3),&east);
      draw_weather(p,1,720,code,phase,false,true,360,1080,4|(16<<3),&west);
      if (memcmp(east.pixel[top],west.pixel[top],(bottom-top)*sizeof(east.pixel[0])))
        different=true;
    }
    assert(different);
  }
}

static void wind_clipping(Panel p, unsigned stride) {
  // The host fill primitive checks each rectangle even without a framebuffer.
  for (int wind=3;wind<=18;wind++)
    for (int code=LW_PARTIAL;code<=LW_STORM;code++)
      for (unsigned phase=0;phase<256;phase+=stride)
        draw_weather(p,1+3*(phase%4),(int)(phase*47%1440),code,phase,false,true,
                     360,1080,(wind<<3)|(phase&7),NULL);
}

static void daytime(Panel p, int month, uint8_t code, unsigned phase, Image *image) {
  bool night=draw(p,month,581,code,phase,false,true,360,1080,image);
  assert(!night);
}

static void distinct(Panel p) {
  static Image frames[11], next;
  for (int code=1; code<=10; ++code) {
    daytime(p,4,code,0,&frames[code]);
    for (int other=1; other<code; ++other)
      assert(memcmp(&frames[code],&frames[other],sizeof(next))!=0);
    if (code>=4) {
      daytime(p,4,code,4,&next);
      assert(memcmp(&frames[code],&next,sizeof(next))!=0);
    }
  }
  for (int season=0; season<4; ++season) {
    daytime(p,1+3*season,1,0,&frames[season]);
    for (int other=0; other<season; ++other)
      assert(memcmp(&frames[season],&frames[other],sizeof(next))!=0);
  }
  // The same inputs must give identical pixels regardless of intervening calls.
  daytime(p,1,1,0,&next);
  assert(memcmp(&frames[0],&next,sizeof(next))==0);
  // Expired weather cannot keep reporting a thunderstorm.
  daytime(p,1,0,0,&next);
  draw(p,1,581,9,0,false,false,421,1017,&frames[0]);
  assert(memcmp(&frames[0],&next,sizeof(next))==0);
}

// Compare the outer 32 pixels of each side. The pet and clock cannot make
// a static sky pass, even when the LCD is playing a full walk.
static unsigned edge_changes(Panel p, const Image *a, const Image *b) {
  unsigned count=0;
  for (int y=0;y<p.h;++y) {
    for (int x=0;x<32;++x) {
      int right=2*p.half-1-x;
      count+=a->pixel[y][x]!=b->pixel[y][x];
      count+=a->pixel[y][right]!=b->pixel[y][right];
    }
  }
  return count;
}

static void winter_evening(Panel p) {
  // Four seconds of 500 ms holds with the pet awake, including both ends.
  static Image frames[9];
  for (int code=LW_LOCAL;code<=LW_CLOUD;++code) {
    unsigned unique=0, peak=0;
    for (unsigned i=0;i<9;++i) {
      bool night=draw(p,12,19*60+8,code,2*i,false,code!=LW_LOCAL,360,1080,&frames[i]);
      assert(night);
      if (i) {
        // In calm skies clouds drift one pixel per hold. Measure their
        // displacement over a full second without relying on moving trees.
        unsigned span=code>=LW_PARTIAL && i>=2 ? 2 : 1;
        unsigned changed=edge_changes(p,&frames[i-span],&frames[i]);
        if (changed>peak) peak=changed;
      }
      unsigned j=0;
      while (j<i && edge_changes(p,&frames[j],&frames[i])) ++j;
      if (j==i) ++unique;
    }
    if (unique<4 || peak<40)
      fprintf(stderr,"Winter %dx%d scene %d: %u distinct margins, peak %u changed pixels\n",
              p.half*2,p.h,code,unique,peak);
    assert(unique>=4 && peak>=40);
  }
}

static void shooting_star(Panel p) {
  int x=p.cx-p.half,w=2*p.half;
  for (int side=0;side<2;++side) {
    QuietValley blocked=side ? (QuietValley){x+55,x+w-8} : (QuietValley){x+8,x+w-55};
    GContext ctx={.panel=GRect(x,p.top,w,p.h)};
    for (unsigned t=0;t<8;++t) {
      // When the pet moves under a shooting star, the opposite side stays empty.
      unsigned frame=32*side+t;
      lw_meteor(&ctx,x,w,p.top,frame,blocked);
      assert(!ctx.fills);
      lw_meteor(&ctx,x,w,p.top,frame,(QuietValley){x+55,x+w-55});
      assert(ctx.fills>0);
      ctx.fills=0;
    }
    lw_meteor(&ctx,x,w,p.top,32*side+8,(QuietValley){x+55,x+w-55});
    assert(!ctx.fills);
  }
}

static void check_daylight(Panel p) {
  static const unsigned samples[][3]={
    {1,421,1017},{1,500,500},{1,900,450},{1,360,1440},{1,65535,65535},{0,421,1017}
  };
  for (unsigned i=0; i<sizeof(samples)/sizeof(*samples); ++i) {
    const unsigned *s=samples[i];
    int start=i==0?421:360, end=i==0?1017:1080;
    int times[]={0,start-1,start,start+49,start+50,end-60,end-1,end,1439};
    for (unsigned j=0; j<sizeof(times)/sizeof(*times); ++j) {
      int t=times[j];
      bool night=draw(p,12,t,9,0,false,s[0],s[1],s[2],NULL);
      assert(night==(t<start || t>=end));
    }
  }
  assert(draw(p,7,720,1,0,true,true,360,1080,NULL));
}

static void motion_limits(void) {
  WorldMotion clock={.hold_ms=50};
  for(unsigned i=0;i<1000;i++){
    world_advance(&clock,false,false,80,false);
    world_advance(&clock,true,true,80,false);
    world_advance(&clock,true,false,20,false);
  }
  assert(!clock.phase && !clock.remainder_ms);
  for(unsigned i=1;i<=1280;i++){
    world_advance(&clock,true,false,21,false);
    assert(clock.phase==(uint8_t)(i/5) && clock.remainder_ms==50*(i%5));
  }
  clock.hold_ms=800;
  world_advance(&clock,true,false,5,true);
  assert(clock.phase==3 && clock.remainder_ms==50);
  world_advance(&clock,true,false,10,false);
  assert(clock.phase==3 && clock.remainder_ms==50);
  // A pet that is off-centre still has a protected gutter at either edge.
  lcd[0][0]=lcd[15][31]=true;
  for(unsigned i=0;i<sizeof(screens)/sizeof(*screens);i++){
    Panel p=screens[i];
    int scale=(int[]){5,6,6,7}[i];
    QuietValley q=lw_edges(lcd,p.cx,p.half,p.h);
    assert(q.left<=p.cx-16*scale-4 && q.right>=p.cx+16*scale+4);
  }
  memset(lcd,0,sizeof(lcd));
}

int main(void) {
  motion_limits();
  wind_codes();
  for (int y=3; y<14; ++y) for (int x=9; x<23; ++x)
    lcd[y][x]=x==9 || x==22 || y==3 || y==13 || (y==7 && (x==12 || x==19));
  bool original[16][32];
  memcpy(original,lcd,sizeof(lcd));
  for (unsigned i=0; i<sizeof(screens)/sizeof(*screens); ++i) {
    distinct(screens[i]);
    trees_in_wind(screens[i]);
    wind_pixels(screens[i]);
    wind_clipping(screens[i],1);
    winter_evening(screens[i]);
    shooting_star(screens[i]);
    check_daylight(screens[i]);
    // Exercise every phase without rasterizing thousands of entire screens.
    for (unsigned phase=0; phase<256; ++phase)
      for (int code=0; code<=10; ++code)
        draw(screens[i],1+3*(phase%4),(int)(phase*47%1440),code,phase,false,true,360,1080,NULL);
  }
  assert(memcmp(original,lcd,sizeof(lcd))==0);
  for (int h=34; h<=90; ++h) {
    Panel p={100,72,h,90};
    check_daylight(p);
    // Alternate edge-to-edge LCD, blank LCD and a character against one side.
    memset(lcd,h%3==0,sizeof(lcd));
    if (h%3==1) for (int y=0; y<16; ++y) lcd[y][h%2?0:31]=true;
    wind_clipping(p,17);
    for (int code=0; code<=10; ++code)
      for (unsigned phase=0; phase<256; phase+=17)
        draw(p,1+3*(phase%4),(int)(phase*43%1440),code,phase,false,true,360,1080,NULL);
  }
  assert(max_fills<=180);
  printf("Landscapes, seasons, motion, daylight and clipping OK, peak %u fills per scene\n",max_fills);
  return 0;
}
