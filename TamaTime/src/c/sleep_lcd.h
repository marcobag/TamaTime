#ifndef BEEPLET_SLEEP_LCD_H
#define BEEPLET_SLEEP_LCD_H

#include "motion.h"

// Two lights-out frames. Only the third byte of the first eight LCD rows
// contains ink after removing the inverse background. Never infer sleep
// from density alone: other screens, menus and the actual packet stay intact.
static const uint8_t sleep_z[2][8]={
  {0,0,0x78,0x08,0x10,0x20,0x40,0x78},
  {0x0e,0x02,0x04,0x08,0x3e,0x80,0,0}
};

static uint8_t sleep_pose(const Motion *motion,const uint8_t detail[13]) {
  if (detail[0]!=1 || (detail[5]&0xe9)!=1 || motion->count ||
      (motion->flags&(MOTION_STALE|MOTION_PAUSED))) return 0;
  const uint8_t *lcd=motion->data+4;
  unsigned pose=lcd[2]==0xff ? 0 : 1;
  for (int i=0;i<64;i++) {
    int ink=i<32 && (i&3)==2 ? sleep_z[pose][i/4] : 0;
    if (lcd[i]!=(0xff^ink)) return 0;
  }
  return pose+1;
}

// Draw in the existing display buffer. Only the small glyph changes
// between frames. The original inverted LCD remains in Motion.data.
static void sleep_paint(bool lcd[16][32],uint8_t pose) {
  for (int y=0;y<8;y++)
    for (int x=0;x<8;x++)
      lcd[y][16+x]=(sleep_z[pose-1][y]&(0x80>>x))!=0;
}

static unsigned sleep_interval(bool seconds,bool glance,bool external) {
  // A visible seconds display already updates at the native cadence.
  return seconds ? 0 : glance || external ? 1000 : 2000;
}
#endif
