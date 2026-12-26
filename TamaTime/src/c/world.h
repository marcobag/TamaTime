#ifndef TAMA_WORLD_H
#define TAMA_WORLD_H

// A scene is determined by the current minute and the last phone snapshot.
// No weather or scenery timer. Sky and foreground use the Pebble 64-colour palette.
static void block(GContext *ctx, int x, int y, int w, int h, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, GRect(x,y,w,h), 0, GCornerNone);
}

static void cloud(GContext *ctx, int x, int y, GColor c) {
  block(ctx,x,y,27,4,c);
  block(ctx,x+4,y-4,19,4,c);
  block(ctx,x+9,y-7,9,3,c);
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

static bool sky_panel(GContext *ctx, const struct tm *tm, int cx, int top, int h, int half, bool sleeping) {
  const int m = tm->tm_hour * 60 + tm->tm_min;
  int sunrise = pair16(s_weather+1), sunset = pair16(s_weather+3);
  time_t now = time(NULL);
  bool valid = s_sky_at && now >= s_sky_at && now - s_sky_at < 125;
  if (!valid || sunrise >= sunset || sunset >= 1440) { sunrise = 360; sunset = 1080; }
  int weather = valid ? s_weather[0] : 0;
  bool night = sleeping || m < sunrise || m >= sunset;
  bool dusk = !night && (m-sunrise < 50 || sunset-m <= 60);
  bool snow = weather >= 6 || (weather == 0 && tm->tm_mon == 11);
  bool rain = weather == 4 || weather == 5;
  int season = ((tm->tm_mon+1)%12)/3;
  GColor sky = night ? GColorFromHEX(0x000055) : dusk ? GColorFromHEX(0xFFAAAA) :
    rain || weather == 3 ? GColorFromHEX(0xAAAAFF) : GColorFromHEX(0x55AAFF);
  GColor far = night ? GColorFromHEX(0x5500AA) : dusk ? GColorFromHEX(0xAA55AA) : GColorFromHEX(0xAAAAFF);
  GColor ridge = night ? GColorFromHEX(0x005555) : GColorFromHEX(0x55AAAA);
  GColor ground = night ? GColorFromHEX(0x0055AA) : snow ? GColorWhite :
    season==3 ? GColorFromHEX(0xFFAA55) : GColorFromHEX(0x55FF55);
  GColor pale = night ? GColorFromHEX(0xAAAAFF) : GColorWhite;
  int x = cx-half, base = top+h, w = half*2;
  graphics_context_set_fill_color(ctx,sky);
  graphics_fill_rect(ctx, GRect(x,top,w,h), 10, GCornersAll);
  if (h < 58) return night;
  if (night) {
    for (int i=0;i<13;i++) {
      int px=x+10+(i*31)%(w-20);
      if (px<cx-w/5 || px>cx+w/5) block(ctx,px,top+6+(i*17)%27,2,2,pale);
    }
    glint(ctx,x+38,top+15,pale);
    glint(ctx,x+w-37,top+24,pale);
    // Eight phases. The terminator moves over a small stepped disc.
    int phase = s_weather[5] & 7;
    for (int j=-3;j<=3;j++) {
      int r = (j==-3 || j==3) ? 5 : (j==-2 || j==2) ? 8 : 10;
      int span = r*(phase>4 ? 8-phase : phase)/2;
      if (span) block(ctx,x+w-26+(phase>4 ? -r : r-span),top+16+j*3,span,3,GColorFromHEX(0xFFFFAA));
    }
  } else if (weather < 3) {
    int t = (m-sunrise)*128/(sunset-sunrise);
    int sx=x+26+t*(w-52)/128, sy=top+11+((t-64)*(t-64)*(h-34))/8192;
    GColor gold = dusk ? GColorFromHEX(0xFFFFAA) : GColorFromHEX(0xFFFF55);
    block(ctx,sx-5,sy-8,10,18,gold);
    block(ctx,sx-9,sy-4,18,10,gold);
    block(ctx,sx-7,sy-6,14,14,gold);
  }
  if (!night || weather >= 2) {
    cloud(ctx,x+10,top+16,pale);
    cloud(ctx,x+w-40,top+21,pale);
    if (weather >= 2) cloud(ctx,cx-29,top+13,pale);
  }
  if (rain || weather >= 6) {
    for (int i=0; i<17; i++) {
      int px=x+7+(23*i + m/5)%(w-16), py=top+9+(i*11+m)%(h-28);
      if (px<cx-w/5 || px>cx+w/5) block(ctx,px,py,2,rain?5:2,pale);
    }
  }
  // Layered stepped ridges leave a quiet valley for the 32 x 16 LCD.
  for (int i=0;i<30;i++) {
    int r = i<15 ? i : 29-i;
    int a = (r < 5 ? 13+3*r : 28-2*(r-5));
    int b = (r < 9 ? 18-r : 9);
    int l=1+i*(w-2)/30, step=1+(i+1)*(w-2)/30-l;
    block(ctx,x+l,base-6-a,step,a,far);
    block(ctx,x+l,base-6-b,step,b,ridge);
  }
  block(ctx,x+1,base-10,w-2,4,ground);
  block(ctx,x+3,base-6,w-6,3,ground);
  block(ctx,x+7,base-3,w-14,3,ground);
  for (int side=-1;side<=1;side+=2) {
    int tx = cx+side*(half-14);
    GColor tree = night ? GColorBlack : GColorFromHEX(0x005555);
    block(ctx,tx-1,base-28,3,19,tree);
    for (int i=0;i<4;i++) block(ctx,tx-2-i*2,base-31+i*4,5+i*4,4,tree);
    if (snow) block(ctx,tx-3,base-32,7,3,GColorWhite);
    if (season==1 || season==2) glint(ctx,tx-side*13,base-11,season==1 ? GColorFromHEX(0xFF55AA) : GColorFromHEX(0xFFFF55));
  }
  return night;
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
                         bool attention,bool seconds,bool clock24,const struct tm *tm) {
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
  if (configured && s_prefs.info==3 && !stale && !(flags&128)) msg="";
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
