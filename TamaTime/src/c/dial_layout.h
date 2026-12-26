#ifndef BEEPLET_DIAL_LAYOUT_H
#define BEEPLET_DIAL_LAYOUT_H

// Positions are in native pixels. Keep the 32x16 LCD a strict integer
// multiple. On Round 2 a little more sky lies below the last LCD row.
typedef struct {
  int header, inset, clock_y, sx, sy, panel_y, half, height, lcd_y, scale, footer;
} DialLayout;

static DialLayout dial_layout(bool round, int height, bool large) {
  if (round && height==260) {
    return large ? (DialLayout){14,72,37,5,4,80,119,123,82,7,210}
                 : (DialLayout){15,72,41,6,5,97,106,108,102,6,210};
  }
  if (!round && height==228) {
    return large ? (DialLayout){0,90,30,5,5,89,100,110,96,6,201}
                 : (DialLayout){0,90,29,6,7,106,93,94,113,5,201};
  }
  // An OS overlay can reduce the usable height. Prioritize a legible time,
  // then the complete LCD, and only then secondary data.
  int inset=round?72:90, first=round?15:0;
  bool header=height>=first+110;
  int start=header ? first+24 : first+(round?15:4);
  bool footer=height>=start+125;
  int end=height-(footer?28:3);
  int sy=(end-start>=135)?5:(end-start>=100)?4:3;
  if (start+sy*10>height) sy=(height-start)/10;
  if (sy<1) sy=0;
  int panel=start+10*sy+4, scale=(end-panel-6)/16;
  if (scale>5) scale=5;
  if (scale<2) scale=0;
  int ph=scale?end-panel:0;
  if (round && ph>16*scale+14) ph=16*scale+14;
  return (DialLayout){header?first:-1,inset,start,5,sy,panel,90,ph,
                      panel+(ph-16*scale)/2,scale,footer?end+1:-1};
}
#endif
