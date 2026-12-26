#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../TamaTime/src/c/sleep_lcd.h"

static void check_frame(const char *rows[8], int expected) {
  uint8_t bytes[70]={1,0,1,3};
  memset(bytes+4,255,64);
  for (int y=0;y<8;y++) for (int x=0;x<8;x++)
    if (rows[y][x]=='#') bytes[6+4*y]^=128>>x;
  Motion m={0};
  uint8_t detail[13]={1,4,2,3,14,1};
  assert(motion_parse(&m,bytes,sizeof(bytes)));
  assert(!m.count && sleep_pose(&m,detail)==expected);
  bool lcd[16][32]={0};
  sleep_paint(lcd,expected);
  sleep_paint(lcd,3-expected);
  sleep_paint(lcd,expected);
  for(int y=0;y<16;y++) for(int x=0;x<32;x++) {
    bool ink=y<8 && x>=16 && x<24 && rows[y][x-16]=='#';
    assert(lcd[y][x]==ink);
    // A one-pixel difference could be a menu. Leave it untouched.
    unsigned i=4+y*4+x/8;
    m.data[i]^=128>>(x%8);
    assert(!sleep_pose(&m,detail));
    m.data[i]^=128>>(x%8);
  }
  assert(!memcmp(m.data,bytes,sizeof(bytes)));
  for(int flags=0;flags<=255;++flags) {
    detail[5]=flags;
    bool asleep=(flags&1) && !(flags&(8|32|64|128));
    assert(sleep_pose(&m,detail)==(asleep?expected:0));
  }
  detail[5]=1; detail[0]=0;
  assert(!sleep_pose(&m,detail));
  detail[0]=1;
  m.flags=MOTION_STALE;
  assert(!sleep_pose(&m,detail));
  m.flags=MOTION_PAUSED;
  assert(!sleep_pose(&m,detail));
  m.flags=0; m.count=2;
  assert(!sleep_pose(&m,detail));
}

int main(void) {
  const char *lower[]={"........","........",".####...","....#...",
                       "...#....","..#.....",".#......",".####..."};
  const char *upper[]={"....###.","......#.",".....#..","....#...",
                       "..#####.","#.......","........","........"};
  check_frame(lower,1);
  check_frame(upper,2);
  assert(!sleep_interval(true,false,false));
  assert(!sleep_interval(true,true,true));
  assert(sleep_interval(false,false,false)==2000);
  assert(sleep_interval(false,true,false)==1000);
  assert(sleep_interval(false,false,true)==1000);
  puts("Sleep poses, transparency, exact matching and clock reuse OK");
}
