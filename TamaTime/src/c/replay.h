#ifndef BEEPLET_REPLAY_H
#define BEEPLET_REPLAY_H

enum { REPLAY_BYTES = 400, REPLAY_HEADER = 5, REPLAY_KEEP = 300 };
typedef struct {
  uint32_t id;
  time_t received, started;
  uint16_t size, offset;
  uint8_t bytes[REPLAY_BYTES], lcd[64], profile, stage;
  bool running, manual, offered, seen;
} Replay;

static uint32_t replay_id(const uint8_t *p) {
  return (uint32_t)p[1] | (uint32_t)p[2]<<8 | (uint32_t)p[3]<<16 | (uint32_t)p[4]<<24;
}

static bool replay_valid(const uint8_t *p, size_t size) {
  if (size<REPLAY_HEADER+4 || size>REPLAY_BYTES || p[0]!=1 || !replay_id(p)) return false;
  unsigned elapsed=0, frames=0;
  for (size_t i=REPLAY_HEADER; i<size;) {
    if (size-i<2 || !p[i] || p[i]>20) return false;
    elapsed+=p[i++];
    unsigned n=p[i++];
    if (elapsed>200 || (n>31 && n!=255)) return false;
    const unsigned span=n==255?64:n*2;
    if (span>size-i) return false;
    if (n!=255) for (unsigned j=0; j<span; j+=2) if (p[i+j]>=64) return false;
    i+=span;
    ++frames;
  }
  return frames>=2;
}

static unsigned replay_decode(Replay *r, bool lcd[16][32]) {
  if (r->offset>=r->size) return 0;
  unsigned hold=r->bytes[r->offset++]*100;
  unsigned n=r->bytes[r->offset++];
  if (n==255) {
    memcpy(r->lcd,r->bytes+r->offset,sizeof(r->lcd));
    r->offset+=sizeof(r->lcd);
  } else {
    for (unsigned i=0; i<n; i++) {
      unsigned index=r->bytes[r->offset++];
      r->lcd[index]=r->bytes[r->offset++];
    }
  }
  // The recorder can sample the same LCD several times. Show it as one
  // pause, with no redraws for duplicate observations.
  while (r->offset+1<r->size && r->bytes[r->offset+1]==0) {
    hold+=100*r->bytes[r->offset];
    r->offset+=2;
  }
  if (hold>1500) hold=1500;
  for (unsigned y=0;y<16;y++)
    for (unsigned x=0;x<32;x++)
      lcd[y][x]=(r->lcd[y*4+(x>>3)] & (128u>>(x&7)))!=0;
  return hold;
}

#endif
