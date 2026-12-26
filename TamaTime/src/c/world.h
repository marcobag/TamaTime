#ifndef TAMA_WORLD_H
#define TAMA_WORLD_H

// A scene is determined by the current minute and the last phone snapshot.
// No weather or scenery timer. Sky and foreground use the Pebble 64-colour palette.
static void block(GContext *ctx, int x, int y, int w, int h, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, GRect(x,y,w,h), 0, GCornerNone);
}

static void glint(GContext *ctx, int x, int y, GColor c) {
  block(ctx, x-3, y, 8, 2, c);
  block(ctx, x, y-3, 2, 8, c);
}

static int pair16(const uint8_t *p) { return p[0] | p[1] << 8; }

static bool celebrate(void) {
  time_t now = time(NULL);
  return s_celebrate && now >= s_celebrate && now - s_celebrate < 60;
}

#include "landscape.h"

static bool sky_panel(GContext *ctx,const struct tm *tm,int cx,int top,int h,int half,
                      bool sleeping,bool lcd[16][32]) {
  time_t now=time(NULL);
  bool valid=s_sky_at && now>=s_sky_at && now-s_sky_at<125;
  return landscape(ctx,tm,cx,top,h,half,sleeping,s_weather,valid,s_world.phase,lcd);
}

static void hearts(GContext *ctx, int left, int y, int n, GColor full, GColor blank) {
  for (int i=0; i<4; i++) {
    int x=left+i*13;
    for (int j=0;j<5;j++) {
      int w = j<3 ? 10 : j==3 ? 6 : 2;
      block(ctx,x+(10-w)/2,y+2*j,w,2,i<n ? full : blank);
    }
    block(ctx,x+4,y,2,2,GColorBlack);
  }
}

static void details_panel(GContext *ctx,int cx,int top,int h,bool lcd[16][32],int half,GColor paper) {
  int mid=top+h/2;
  graphics_context_set_fill_color(ctx,paper);
  graphics_fill_rect(ctx,GRect(cx-half,top,2*half,h),10,GCornersAll);
  if (h>=70) {
    for (int y=0;y<16;y++) for (int x=0;x<32;x++)
      if (lcd[y][x]) block(ctx,cx-84+2*x,mid-27+2*y,2,2,GColorBlack);
  }
  int left=h>=70 ? cx-14 : cx-54;
  int y=h>=70 ? mid-33 : mid-22;
  label(ctx,"Cibo",GColorBlack,GRect(left,y,48,22),GTextAlignmentLeft);
  label(ctx,"Gioia",GColorBlack,GRect(left,y+20,48,22),GTextAlignmentLeft);
  for (int i=0;i<2;i++) {
    for(int j=0;j<4;j++) {
      int x=left+41+j*13;
      GColor c=j<s_detail[1+i] ? GColorBlack : GColorFromHEX(0x55AAAA);
      int r=y+10+i*20;
      block(ctx,x,r,10,5,c); block(ctx,x+2,r+5,6,2,c);
      block(ctx,x+4,r+7,2,2,c); block(ctx,x+4,r,2,2,paper);
    }
  }
  if (h>=70 && s_detail[3]<100 && s_detail[4]<100) {
    char text[24];
    snprintf(text,sizeof(text),"%d %s   /   %d %s",s_detail[3],s_detail[3]==1?"anno":"anni",s_detail[4],s_detail[5]&16?"g":"oz");
    label(ctx,text,GColorBlack,GRect(cx-84,mid+7,168,23),GTextAlignmentCenter);
  }
}

static void status_strip(GContext *ctx,int cx,int y,bool configured,bool stale,bool paused,
                         bool attention,bool seconds,bool clock24,const struct tm *tm,bool peek) {
  bool valid = s_detail[0] == 1;
  int flags=valid?s_detail[5]:0;
  int need=valid?s_detail[6]:0;
  int eta=pair16(s_detail+9), shift=pair16(s_detail+11);
  static const char *const needs[]={"","MEDICINA","LUCE OFF","HO FAME","GIOCHIAMO?","DISCIPLINA","PULIZIA","TI CERCA"};
  char text[24];
  const char *msg = NULL;
  GColor ink = dial_accent();
  if (!configured) msg=seconds || !clock24 ? "DA PEBBLE" : "DAL TELEFONO";
  else if (stale || (flags&128)) {
    offline_line(text,sizeof(text),tm,seconds || !clock24);
    msg=s_prefs.disconnect==0 ? text : "";
  }
  else if (paused || (flags&8)) msg="PAUSA";
  else if (flags&32) msg="IN RICORDO";
  else if (flags&64) msg="UOVO";
  else if (need>0 && need<8) msg=needs[need];
  else if (attention) msg="TI CERCA";
  else if (peek) msg=NULL;
  else if (s_prefs.info==2) msg="";
  else if (s_prefs.info==1 && valid && s_detail[1]<=4 && s_detail[2]<=4) msg=NULL;
  else if (celebrate()) msg="EVOLUZIONE!";
  else if (flags&1) {
    if (s_detail[7]<24 && s_detail[8]<60)
      snprintf(text,sizeof(text),"Zzz  %02d:%02d",s_detail[7],s_detail[8]);
    else snprintf(text,sizeof(text),"Zzz");
    msg=text;
  } else if (valid && eta>0 && eta<=120) {
    snprintf(text,sizeof(text),"CRESCE ~%dm",eta);
    msg=text;
  } else if (flags&4) {
    if (shift<1440) {
      int end = (tm->tm_hour*60+tm->tm_min+shift)%1440;
      snprintf(text,sizeof(text),"TATA %02d:%02d",end/60,end%60);
      msg=text;
    } else msg="TATA";
  } else if (!valid || s_detail[1]>4 || s_detail[2]>4) msg="BEEPLET";
  if (configured && !peek && s_prefs.info==3 && !stale && !(flags&128)) msg="";
  if (stale || attention || need || (flags&128)) ink=GColorFromHEX(0xFFAA00);
  bool tail=seconds || !clock24;
  int width=tail?106:144, left=cx-(tail?78:72);
  if (msg) label(ctx,msg,ink,GRect(left,y,width,24),GTextAlignmentCenter);
  else {
    int x=left+width/2;
    hearts(ctx,x-53,y+9,s_detail[1],GColorFromHEX(0xFFFF55),GColorDarkGray);
    hearts(ctx,x+4,y+9,s_detail[2],GColorFromHEX(0xFF55AA),GColorDarkGray);
  }
  if (tail) {
    const char *period=clock24?"":tm->tm_hour<12?"AM":"PM";
    if (clock24) snprintf(text,sizeof(text),":%02d",tm->tm_sec);
    else if (seconds) snprintf(text,sizeof(text),"%02d %s",tm->tm_sec,period);
    else snprintf(text,sizeof(text),"%s",period);
    label(ctx,text,GColorWhite,GRect(cx+32,y,43,24),GTextAlignmentRight);
  }
}
#endif
