#ifndef BEEPLET_LANDSCAPE_H
#define BEEPLET_LANDSCAPE_H

// A pure renderer. No timer, allocation, radio, sensor or persistence. Each
// frame is reconstructed from the current minute and the pet's playback phase.
enum { LW_LOCAL, LW_CLEAR, LW_PARTIAL, LW_CLOUD, LW_DRIZZLE, LW_RAIN,
       LW_FLURRY, LW_SNOW, LW_SLEET, LW_STORM, LW_FOG };
enum { LW_WINTER, LW_SPRING, LW_SUMMER, LW_FALL };

// Wind bearings describe the source. Positive x travels right. North
// comes from the horizon towards the foreground on a north-up landscape.
typedef struct { int strength, x, depth; bool directed; } LWFlow;
static LWFlow lw_wind(uint8_t packed,bool valid) {
  int code=packed>>3;
  if (!valid || code>18) return (LWFlow){0};
  if (code<3) return (LWFlow){.strength=code};
  static const int8_t x[]={0,-1,-2,-1,0,1,2,1};
  static const int8_t depth[]={2,1,0,-1,-2,-1,0,1};
  int from=(code-3)/2;
  return (LWFlow){1+((code-3)&1),x[from],depth[from],true};
}

static int lw_wave(unsigned n) {
  int p = n & 31;
  return (p < 16 ? p : 31-p)-7;
}

// Protect the entire silhouette, including open mouths and the space between
// the ears. Also leave room in the centre for the pet's next step.
typedef struct { int left, right; } QuietValley;
static QuietValley lw_edges(bool lcd[16][32], int cx, int half, int h) {
  int scale = half==119 ? 7 : half==106 || half==100 ? 6 : (h-6)/16;
  if (half<=93 && scale>5) scale=5;
  int lo=10, hi=21;
  for (int row=0; row<16; row++) {
    for (int col=0;col<lo;col++) if (lcd[row][col]) { lo=col; break; }
    for (int col=31;col>hi;col--) if (lcd[row][col]) { hi=col; break; }
  }
  return (QuietValley){cx+(lo-16)*scale-4,cx+(hi-15)*scale+4};
}

// Wrap at the sides without ever drawing into the clock or off the panel.
static void lw_cloud_row(GContext *ctx,int left,int width,int offset,int y,int w,int h,GColor c) {
  if(offset>=width) offset-=width;
  int span=width-offset;
  if(w>span) {
    block(ctx,left,y,w-span,h,c);
    w=span;
  }
  block(ctx,left+offset,y,w,h,c);
}

static void lw_cloud(GContext *ctx,int left,int width,int offset,int y,int w,
                     GColor top,GColor shade,LWFlow flow,unsigned phase) {
  if(!flow.directed) offset+=lw_wave(phase/2);
  else if(flow.x) {
    // One wrap has no backwards leg. Diagonal winds carry the cloud
    // towards or away from the viewer along the same path.
    int step=(int)phase*flow.x*flow.strength;
    offset+=((unsigned)step&255)*width/256;
    if(offset>=width) offset-=width;
    y+=flow.depth*(flow.x>0?1:-1)*(offset-width/2)/30;
  } else {
    // Across the horizon, separate near and distant lanes. A cloud
    // narrows as it reaches the edge and re-enters on its next pass.
    unsigned t=(phase*flow.strength+(unsigned)offset)&63;
    if(flow.depth<0) t=63-t;
    int edge=t<32?(int)t:63-(int)t;
    if(edge<2) return;
    int span=20+(w-20)*(edge<12?edge:12)/12;
    offset+=(w-span)/2;
    w=span;
    y+=((int)t-31)/6;
  }
  lw_cloud_row(ctx,left,width,offset,y,w,5,shade);
  lw_cloud_row(ctx,left,width,offset+3,y-3,w-7,5,top);
  lw_cloud_row(ctx,left,width,offset+8,y-7,w-18,5,top);
  lw_cloud_row(ctx,left,width,offset+12,y-10,9,4,top);
}

static void lw_tree(GContext *ctx,int x,int base,int season,bool night,bool snowy,int sway,int bend) {
  GColor bark=night ? GColorBlack : GColorFromHEX(0x550055);
  block(ctx,x-2,base-22,5,23,bark);
  if (season==LW_WINTER) {
    // The trunk stays rooted. The flexible top follows the wind first.
    for (int i=0;i<4;i++) {
      int r=3+3*i,y=base-34+i*6+bend*(3-i)/3;
      int left=x-r+sway*(3-i)/3;
      block(ctx,left,y,2*r+1,7,night?GColorBlack:GColorFromHEX(0x005555));
      block(ctx,left,y,r+3,3,snowy?GColorWhite:night?GColorFromHEX(0x0055AA):GColorFromHEX(0x55AAAA));
    }
    return;
  }
  bool spring=season==LW_SPRING, fall=season==LW_FALL;
  GColor deep=spring ? GColorFromHEX(0xAA0055) : fall ? GColorFromHEX(0xAA5500) : GColorFromHEX(0x005500);
  GColor mid=spring ? GColorFromHEX(0xFF55AA) : fall ? GColorFromHEX(0xFF5500) : GColorFromHEX(0x00AA55);
  GColor bright=spring ? GColorFromHEX(0xFFAAAA) : fall ? GColorFromHEX(0xFFAA00) : GColorFromHEX(0xAAFF55);
  if(night) { bright=mid; mid=deep; deep=GColorBlack; }
  block(ctx,x-7,base-16,16,6,deep);
  block(ctx,x-13,base-24,27,11,deep);
  block(ctx,x-12,base-25,24,9,mid);
  block(ctx,x-8+sway,base-30+bend,18,8,mid);
  block(ctx,x-5+sway,base-33+bend,11,8,bright);
  block(ctx,x-10+sway,base-27+bend,9,7,bright);
  block(ctx,x+4,base-22,5,4,bright);
  if (spring) {
    glint(ctx,x-6+sway,base-23+bend,night?GColorFromHEX(0xFFAAAA):GColorWhite);
    block(ctx,x+3,base-28,3,3,GColorWhite);
  }
  if(snowy) {
    block(ctx,x-6+sway,base-34+bend,14,4,GColorWhite);
    block(ctx,x-13,base-27,8,4,GColorWhite);
  }
}

// Size changes survive the limited contrast of a reflective display.
// The two stars brighten at different times on the existing pose clock.
static void lw_star(GContext *ctx,int x,int y,unsigned frame,QuietValley quiet) {
  if(x+6>quiet.left && x-5<quiet.right) return;
  static const uint8_t rays[8]={0,1,3,5,3,1,0,0};
  int r=rays[(frame>>1)&7];
  GColor c=r>=3 ? GColorWhite : GColorFromHEX(0xAAAAFF);
  block(ctx,x-r,y,2*r+2,2,c);
  if(r) block(ctx,x,y-r,2,2*r+2,c);
  if(r==5) block(ctx,x-1,y-1,4,4,c);
}

static void lw_meteor(GContext *ctx,int x,int w,int top,unsigned frame,QuietValley quiet) {
  // Alternate sides once per pass. A moving pet can occlude the trail,
  // but must never send a shooting star across the panel mid-flight.
  unsigned t=frame&31;
  if(t>7) return;
  int dir=(frame&32)?-1:1;
  int px=(dir>0 ? x : x+w-2)+dir*(16+3*(int)t);
  int py=top+29+2*(int)t;
  if(dir>0 ? px+5>quiet.left : px-3<quiet.right) return;
  block(ctx,px-dir*12,py-6,3,2,GColorFromHEX(0x5555AA));
  block(ctx,px-dir*8,py-4,4,2,GColorFromHEX(0xAAAAFF));
  block(ctx,px-dir*4,py-2,4,2,GColorFromHEX(0xAAFFFF));
  glint(ctx,px,py,GColorWhite);
}

static void lw_moon(GContext *ctx,int x,int y,int phase) {
  for(int j=-3;j<=3;j++) {
    int r=(j==-3 || j==3)?5:(j==-2 || j==2)?8:10;
    int span=r*(phase>4 ? 8-phase : phase)/2;
    if(span) block(ctx,x+(phase>4?-r:r-span),y+j*3,span,3,GColorFromHEX(0xFFFFAA));
  }
}

static void lw_bolt(GContext *ctx,int x,int y,unsigned phase) {
  // A small stepped fork stays visible. Its tip pulses gently. Never flash
  // the display, switch the backlight on or invert the pet.
  bool pulse=((phase>>1)&15)<3;
  GColor spark=GColorFromHEX(0xFFFF55);
  block(ctx,x+2,y,9,4,spark);
  block(ctx,x-1,y+4,9,4,spark);
  block(ctx,x-4,y+8,15,4,spark);
  block(ctx,x+2,y+12,6,4,spark);
  if(pulse) spark=GColorWhite;
  block(ctx,x,y+16,5,4,spark);
  block(ctx,x-2,y+20,4,3,spark);
  if(pulse) block(ctx,x-4,y+23,3,3,GColorFromHEX(0xFFFFAA));
}

static void lw_house(GContext *ctx,int x,int y,bool dark,bool glow,bool snow) {
  GColor deep=GColorFromHEX(0x000055);
  GColor wall=dark?GColorFromHEX(0x5555AA):GColorFromHEX(0xFFFFAA);
  GColor roof=snow?GColorWhite:dark?GColorFromHEX(0xFF0055):GColorFromHEX(0xFF5500);
  GColor lit=glow?GColorFromHEX(0xFFFF55):GColorFromHEX(0x55AAFF);
  block(ctx,x+6,y-29,6,15,deep);
  block(ctx,x+8,y-28,2,12,roof);
  block(ctx,x-14,y-19,28,20,deep);
  block(ctx,x-12,y-17,24,16,wall);
  for (int i=0;i<8;i++) {
    block(ctx,x-2-2*i,y-32+2*i,4+4*i,4,deep);
    if (i) block(ctx,x+1-2*i,y-32+2*i,4*i-2,2,roof);
  }
  block(ctx,x-15,y-16,30,2,roof);
  block(ctx,x-4,y-12,8,12,deep);
  block(ctx,x-2,y-10,4,10,GColorFromHEX(0xAA5500));
  block(ctx,x,y-6,2,2,GColorFromHEX(0xFFAA00));
  for (int side=-1;side<=1;side+=2) {
    int a=x+8*side;
    block(ctx,a-3,y-12,6,8,deep);
    block(ctx,a-2,y-11,4,6,lit);
  }
  block(ctx,x-2,y-22,4,4,lit);
  block(ctx,x-5,y+1,10,2,GColorFromHEX(0xAAAAAA));
  block(ctx,x-7,y+4,14,2,GColorFromHEX(0xAAAAAA));
}

// Pixels are 2x2. Coalesce each horizontal run. The same run enlarged by
// one pixel outlines the reading against moving stars, sunlight or fog.
static void lw_degrees(GContext *ctx,int x,int y,int degrees,GColor ink,int pad) {
  static const uint8_t mini[10][7]={
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12}
  };
  if (degrees<0) {
    block(ctx,x-pad,y+6-pad,8+pad*2,2+pad*2,ink);
    x+=10;
    degrees=-degrees;
  }
  for (int d=degrees>=100?100:degrees>=10?10:1;d;d/=10) {
    const uint8_t *digit=mini[degrees/d%10];
    for (int r=0;r<7;r++) {
      int col=0;
      while (col<5) {
        if (!(digit[r] & (16>>col))) { col++; continue; }
        int start=col++;
        while (col<5 && (digit[r] & (16>>col))) col++;
        block(ctx,x+start*2-pad,y+r*2-pad,(col-start)*2+2*pad,2+2*pad,ink);
      }
    }
    x+=12;
  }
  block(ctx,x+1-pad,y-pad,4+2*pad,2+2*pad,ink);
  block(ctx,x+1-pad,y+4-pad,4+2*pad,2+2*pad,ink);
  block(ctx,x-pad,y+1-pad,2+2*pad,4+2*pad,ink);
  block(ctx,x+4-pad,y+1-pad,2+2*pad,4+2*pad,ink);
}

// Draw between the sky and the LCD, on the same updates as the landscape.
// Check the small strip actually used by the digits, not the pet's feet.
static inline void lw_reading(GContext *ctx,int cx,int half,int top,int lcd_y,int scale,
                              bool lcd[16][32],bool dark,int code,int degrees) {
  if (degrees < -99 || degrees > 199) return;
  const bool cloudy=code>=LW_PARTIAL && code<=LW_STORM;
  const int width=degrees<0 ? (degrees<=-10?40:28) : degrees>=100 ? 42 : degrees>=10 ? 30 : 18;
  const int y=top+(cloudy?13:11);
  const int x=cx-half+29,left=x-width/2;
  const int first=cx-16*scale;
  for (int row=0;row<16 && lcd_y+row*scale<y+16;row++) {
    if (lcd_y+(row+1)*scale<=y-2) continue;
    for (int col=0;col<32 && first+col*scale<left+width+2;col++)
      if (lcd[row][col] && first+(col+1)*scale>left-2) return;
  }
  if (cloudy) {
    const GColor shade=dark?GColorFromHEX(0x0055AA):GColorFromHEX(0x55AAFF);
    const GColor paper=dark?GColorFromHEX(0x5555AA):GColorWhite;
    block(ctx,x-24,top+22,48,5,shade);
    block(ctx,x-18,top+25,36,8,shade);
    block(ctx,x-24,top+16,48,9,paper);
    block(ctx,x-21,top+13,42,15,paper);
    block(ctx,x-18,top+10,36,20,paper);
    block(ctx,x-13,top+8,24,4,paper);
    block(ctx,x-5,top+4,13,7,paper);
  } else {
    lw_degrees(ctx,left,y,degrees,dark?GColorBlack:GColorWhite,1);
  }
  lw_degrees(ctx,left,y,degrees,dark?GColorWhite:GColorBlack,0);
}

static bool landscape(GContext *ctx,const struct tm *tm,int cx,int top,int h,int half,
                      bool sleeping,const uint8_t weather[6],bool valid,unsigned phase,
                      bool lcd[16][32]) {
  int m=tm->tm_hour*60+tm->tm_min;
  int rise=weather[1]+256*weather[2],set=weather[3]+256*weather[4];
  if (!valid || rise>=set || set>=1440) { rise=360; set=1080; }
  const int code=valid && weather[0]<=LW_FOG ? weather[0] : LW_LOCAL;
  bool night=sleeping || m<rise || m>=set;
  bool dusk=!night && (m-rise<50 || set-m<=60);
  int season=((tm->tm_mon+1)%12)/3;
  bool storm=code==LW_STORM, fog=code==LW_FOG;
  bool heavy=storm || code==LW_RAIN || code==LW_SNOW;
  bool snow=code==LW_FLURRY || code==LW_SNOW || code==LW_SLEET;
  bool wet=code>=LW_DRIZZLE && code<=LW_STORM;
  bool winter=season==LW_WINTER,spring=season==LW_SPRING,fall=season==LW_FALL;
  int x=cx-half,w=2*half,base=top+h;
  GColor sky=night ? GColorFromHEX(0x000055) :
    fog ? GColorFromHEX(0xAAAAAA) : storm ? GColorFromHEX(0x5555AA) :
    dusk ? GColorFromHEX(0xFFAAAA) : code==LW_RAIN ? GColorFromHEX(0x5555AA) :
    code==LW_CLOUD || wet ? GColorFromHEX(0xAAAAFF) :
    spring ? GColorFromHEX(0x55FFFF) : fall ? GColorFromHEX(0xFFAA55) : GColorFromHEX(0x55AAFF);
  graphics_context_set_fill_color(ctx,sky);
  graphics_fill_rect(ctx,GRect(x,top,w,h),10,GCornersAll);
  if(h<58) return night;
  QuietValley quiet=lw_edges(lcd,cx,half,h);
  unsigned frame=(phase+(unsigned)m*3u)&255;
  LWFlow flow=lw_wind(weather[5],valid);
  GColor pale=night?GColorFromHEX(0xAAAAFF):GColorWhite;
  GColor mist=night?GColorFromHEX(0x5555AA):GColorFromHEX(0xAAFFFF);
  if(night && !fog && !storm) {
    for(int i=0;i<9;i++){
      int px=x+12+(i*31)%(w-24),py=top+7+(i*17)%26;
      if(px<quiet.left || px>quiet.right) block(ctx,px,py,2,2,pale);
    }
    if(!wet) {
      if(code<LW_PARTIAL) {
        lw_star(ctx,x+28,top+13,frame,quiet);
        lw_star(ctx,x+w-13,top+41,frame+7,quiet);
        if(!sleeping && h>=90) lw_meteor(ctx,x,w,top,frame,quiet);
      }
      lw_moon(ctx,x+w-29,top+16,weather[5]&7);
    }
  } else if(!night && code<LW_CLOUD) {
    int t=(m-rise)*128/(set-rise);
    int sx=x+26+t*(w-52)/128,sy=top+13+((t-64)*(t-64)*(h-38))/8192;
    GColor gold=dusk?GColorFromHEX(0xFFFFAA):GColorFromHEX(0xFFFF55);
    block(ctx,sx-6,sy-10,12,20,gold);
    block(ctx,sx-10,sy-6,20,12,gold);
    block(ctx,sx-8,sy-8,16,16,gold);
    block(ctx,sx-4,sy-8,7,3,GColorFromHEX(0xFFFFAA));
  }

  if(code>=LW_PARTIAL && !fog) {
    GColor light=heavy?GColorFromHEX(0xAAAAAA):pale;
    GColor shade=storm?GColorFromHEX(0x550055):heavy?GColorFromHEX(0x555555):
      night?GColorFromHEX(0x5555AA):GColorFromHEX(0xAAFFFF);
    if(night) light=storm?GColorFromHEX(0x5555AA):GColorFromHEX(0xAAAAFF);
    unsigned travel=flow.directed ? phase : frame;
    lw_cloud(ctx,x+3,w-6,9,top+15,heavy?52:38,light,shade,flow,travel);
    lw_cloud(ctx,x+3,w-6,w-52,top+21,37,light,shade,flow,travel);
    if(code>=LW_CLOUD) lw_cloud(ctx,x+3,w-6,half-40,top+(flow.directed?15:12),45,light,shade,flow,travel);
    if(heavy) lw_cloud(ctx,x+3,w-6,w-84,top+(flow.directed?15:12),48,light,shade,flow,travel);
  } else if(!night && !fog) {
    // Two small birds bank in opposite phases near the quieter horizon.
    int px=(m<(rise+set)/2 ? x+w-43 : x+30)+lw_wave(frame/2);
    for(int i=0;i<2;i++) {
      int bx=px+14*i,by=top+19-i*6,dy=((frame/2+i)&1)?-2:1;
      if(bx-5<quiet.right && bx+6>quiet.left) continue;
      GColor bird=GColorFromHEX(0x005555);
      block(ctx,bx-5,by+dy,4,2,bird);block(ctx,bx+1,by+dy,4,2,bird);
      block(ctx,bx-2,by,4,2,bird);
    }
  }
  // Two stepped ridges slope down towards the character. Mirror the
  // profile using whole spans rather than drawing individual pixels.
  GColor far=night?GColorFromHEX(0x5500AA):fog?GColorFromHEX(0xAAFFFF):dusk?GColorFromHEX(0xAA55AA):
    winter?GColorFromHEX(0xAAAAFF):fall?GColorFromHEX(0xFF5555):spring?GColorFromHEX(0x55AAAA):GColorFromHEX(0x00AAAA);
  GColor near=night?GColorFromHEX(0x005555):fog?GColorFromHEX(0xAAAAAA):winter?GColorFromHEX(0x55AAAA):
    fall?GColorFromHEX(0xAA5500):GColorFromHEX(0x00AA55);
  GColor turf=night?(winter||snow?GColorFromHEX(0x0055AA):fall?GColorFromHEX(0x550055):GColorFromHEX(0x005555)):
    snow?GColorWhite:winter?GColorFromHEX(0xAAFFFF):fall?GColorFromHEX(0xFFAA00):
    spring?GColorFromHEX(0xAAFF55):GColorFromHEX(0x55FF55);
  static const uint8_t peaks[12]={19,24,30,36,32,27,23,20,18,16,14,14};
  for(int i=0;i<24;i++) {
    int r=i<12?i:23-i;
    int a=peaks[r],l=1+i*(w-2)/24,step=1+(i+1)*(w-2)/24-l;
    block(ctx,x+l,base-a,step,a-6,far);
    if((winter||snow) && r>=2 && r<=4)
      block(ctx,x+l,base-a,step,r==3?7:4,pale);
    int b=11+(r<6?(6-r)*2:0);
    block(ctx,x+l,base-b,step,b-6,near);
  }
  block(ctx,x+1,base-10,w-2,4,turf);
  block(ctx,x+3,base-6,w-6,3,turf);
  block(ctx,x+7,base-3,w-14,3,turf);
  for(int side=-1;side<=1;side+=2) {
    int tx=cx+side*(half-19);
    if (side>0) {
      lw_house(ctx,tx-1,base-10,night,night && !sleeping,snow);
      continue;
    }
    int gust=flow.strength ? lw_wave(phase+(side>0?4:0)) : 0;
    int sway=flow.strength==2 ? gust*(winter?3:2)/7 : gust/5;
    int bend=0;
    if(flow.directed) {
      int lean=flow.strength==2 ? 1+(gust+7)/5 : (gust+7)/7;
      sway=flow.x*lean/2;
      bend=flow.depth*lean/3;
    }
    lw_tree(ctx,tx,base-9,season,night,snow,sway,bend);
    if(!winter && !snow && !fog) {
      for(int i=0;i<3;i++) {
        int px=tx-side*(12+10*i);
        GColor tip=fall?GColorFromHEX(0xFF5500):spring?GColorFromHEX(0xFF55AA):GColorFromHEX(0xFFFF55);
        if(night || fall) block(ctx,px,base-7+(i%2)*2,4,2,tip);
        else {block(ctx,px,base-12-i%2,2,5,GColorFromHEX(0x005500));block(ctx,px-1,base-14-i%2,5,4,tip);}
      }
    }
  }
  if(fog) {
    // Two shallow banks of mist cross the distant hills. The foreground
    // remains darker so it is distinct from the shape of the pet.
    int level=base-18;
    block(ctx,x+1,level,w-2,4,mist);
    block(ctx,x+4,level-3,w-8,3,mist);
    for(int i=0;i<6;i++) {
      int y=top+13+i*(h-33)/5,width=26+((i*17)%24);
      int dx=lw_wave(frame+i*4);
      int l=(i&1)? x+11+dx : x+w-13-width+dx;
      GColor haze=i%2?mist:pale;
      block(ctx,l,y,width,3,haze);
      block(ctx,l+6,y-3,width-9,3,haze);
      block(ctx,l+12,y-5,10,2,haze);
    }
  } else if(wet) {
    // Stratify the two gutters independently. Multiplying X and Y by a
    // shared index creates visible stripes on certain panel dimensions.
    static const uint8_t lanes[12]={2,24,11,30,17,5,21,13,28,8,19,1};
    static const uint8_t rows[12]={3,24,16,8,30,21,12,27,19,10,1,29};
    int n=heavy?12:code==LW_SLEET?8:5;
    int bolt=x+w-quiet.right>=26 ? x+w-16 : x+13;
    int span=half-57,range=h-37;
    for(int i=0;i<2*n;i++) {
      int lane=i/2,side=i&1;
      bool flake=snow && (code!=LW_SLEET || (i&2));
      int speed=flake?2:heavy?7:4;
      if(flow.depth) speed+=flow.depth*flow.strength/4;
      int fall=(rows[lane]*range/32+side*13+(int)frame*speed)%range;
      int dx=9+lanes[(lane+3*side)%12]*span/32;
      int px=side?x+w-dx-3:x+dx;
      // Gravity always points down. Project the crosswind at the actual
      // height of each drop, with a larger drift for the slower flakes.
      int cross=flow.x*flow.strength;
      px+=cross*(fall-range/2)/(flake?10:14);
      if(flake) px+=lw_wave(frame+i*5)/(cross?6:2);
      if(px<x+4 || px+5>x+w || (px+5>quiet.left && px-4<quiet.right)) continue;
      int y=top+20+fall;
      if(storm && px>bolt-12 && px<bolt+15 && y<top+47) continue;
      if (flake) {
        if(heavy && i%5==0) glint(ctx,px,y,pale);
        else block(ctx,px,y,3,3,pale);
      } else {
        int slant=cross>0?1:cross<0?-1:0;
        if(heavy) {
          block(ctx,px,y,2,5,pale);
          block(ctx,px+slant*flow.strength,y+4,2,5,pale);
        } else if(slant) {
          block(ctx,px,y,2,2,pale);
          block(ctx,px+slant,y+2,2,2,pale);
        } else block(ctx,px,y,2,4,pale);
      }
    }
    if(storm) lw_bolt(ctx,bolt,top+18,frame);
  } else if(!winter && !sleeping) {
    for(int i=0;i<4;i++) {
      int dx=22+i*5+lw_wave(frame+i*5);
      int px=(i&1)?x+w-dx:x+dx;
      if(px+5>quiet.left && px-5<quiet.right) continue;
      int y=top+23+((int)frame+i*11)%(h-35);
      if ((i&1) && y>=base-44) continue;
      if(night) {
        if((frame+i*7)&8) glint(ctx,px,y,GColorFromHEX(0xFFFF55));
        else block(ctx,px,y,2,2,GColorFromHEX(0xFFAA00));
      } else if(spring || fall) {
        block(ctx,px,y,4,3,spring?GColorFromHEX(0xFF55AA):GColorFromHEX(0xFF5500));
        block(ctx,px+2,y-2,3,2,spring?GColorWhite:GColorFromHEX(0xFFAA00));
      } else if(i==1) {
        int lift=frame&2?3:1;
        block(ctx,px-4,y-lift,4,4,GColorFromHEX(0xFFAA00));
        block(ctx,px+2,y-lift,4,4,GColorFromHEX(0xFFAA00));
        block(ctx,px,y-1,2,4,GColorBlack);
      }
    }
  }
  return night;
}
#endif
