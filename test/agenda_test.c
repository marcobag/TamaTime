#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
static time_t clock_s=1000;
#define time(ptr) clock_s
#include "../TamaTime/src/c/agenda.h"
#include "../TamaTime/src/c/agenda_view.h"
#undef time

static struct tm date={.tm_year=126,.tm_mon=2,.tm_mday=16};
static DayPlan at(int m) {
  date.tm_hour=m/60;
  date.tm_min=m%60;
  return agenda_today(&date);
}
int main(void) {
  uint8_t sample[]={
    1,125,26,3,16,3,
    88,2,118,2,3,0,'A',0xc3,0xa8,
    12,3,57,3,65,0,'B',
    86,4,146,4,129,0,'C'
  };
  assert(agenda_read(sample,sizeof(sample),clock_s));
  DayEvent *e=s_day.events;
  assert(!strcmp(e[0].title,"Aè") && e[1].color==1 && e[2].color==2);
  for(int m=0;m<1440;m++) {
    DayPlan p=at(m);
    assert(p.next==(m<600?e:m<780?e+1:m<1110?e+2:NULL));
    assert(p.after==(m<600?e+1:m<780?e+2:NULL));
    assert(p.now==(m>=600&&m<630?e:m>=780&&m<825?e+1:m>=1110&&m<1170?e+2:NULL));
    AgendaRows r=agenda_rows(&p);
    assert(dial_event(&p)==(p.next?p.next:p.now));
    assert(r.first==(p.now?p.now:p.next));
    assert(r.second==(p.now?p.next:p.after));
    assert(!r.second || (r.first && r.first->start<=r.second->start));
    assert(!r.first_more && !r.second_more);
  }
  AgendaLabel l=agenda_label(e,NULL,608,true,0);
  assert(!strcmp(l.clock,"Ora (10:30)") && !strcmp(l.note,"altri 22 min"));
  l=agenda_label(e,NULL,629,false,0);
  assert(!strcmp(l.clock,"Ora (10:30 AM)") && !strcmp(l.note,"1 min"));
  l=agenda_label(e+1,e,608,true,0);
  assert(!strcmp(l.clock,"13:00 - 13:45") && !*l.note);
  l=agenda_label(e+1,NULL,608,false,0);
  assert(!strcmp(l.clock,"1:00 PM - 1:45 PM") && !*l.note);
  l=agenda_label(e+1,NULL,750,true,0);
  assert(!strcmp(l.clock,"13:00") && !strcmp(l.note,"tra 30 min"));
  DayEvent adjacent={.start=630,.end=700};
  l=agenda_label(&adjacent,e,615,true,0);
  assert(!strcmp(l.note,"A seguire"));
  adjacent.start=629;
  l=agenda_label(&adjacent,e,615,true,1);
  assert(!strcmp(l.clock,"10:29  +1") && !strcmp(l.note,"Si sovrappone"));
  DayEvent night={.start=1380,.end=1475};
  l=agenda_label(&night,NULL,1140,true,0);
  assert(!strcmp(l.clock,"23:00"));
  l=agenda_label(&night,NULL,1410,false,0);
  assert(!strcmp(l.clock,"Ora (12:35 AM)") && !strcmp(l.note,"1 h 05 min"));
  ++date.tm_mday;
  assert(!at(100).next);
  --date.tm_mday;
  e[0].end=900;
  e[1].extra=1;
  e[2].start=e[1].start;
  assert(at(700).simultaneous==1 && at(700).now==e && at(700).next==e+1);
  DayPlan overlap=at(700);
  assert(agenda_rows(&overlap).second_more==1 && agenda_rows(&overlap).second==e+1);
  assert(!agenda_rows(&overlap).first_more);
  DayPlan early=at(550);
  assert(!agenda_rows(&early).first_more && agenda_rows(&early).second_more==1);
  e[0].end=630;
  DayPlan together=at(700);
  assert(together.simultaneous==1 && agenda_rows(&together).first_more==0);
  assert(agenda_rows(&together).first==e+1 && agenda_rows(&together).second==e+2);
  together.simultaneous=2;
  assert(agenda_rows(&together).first_more==1 && !agenda_rows(&together).second_more);
  e[0].end=900;
  assert(at(780).now==e+1 && !at(780).next);
  assert(at(825).now==e+2 && !at(825).next);
  uint8_t heartbeat[]={2,60};
  clock_s+=120;
  assert(agenda_read(heartbeat,2,clock_s) && at(880).now==e+2);
  clock_s+=60;
  assert(!at(880).now && !agenda_read(heartbeat,2,clock_s));
  assert(agenda_read(sample,sizeof(sample),clock_s));
  clock_s--;
  assert(!at(100).next);
  for (size_t n=0;n<sizeof(sample);n++) {
    assert(!agenda_read(sample,n,clock_s));
    assert(!s_day.count && !e[0].title[0]);
  }
  for(size_t i=0;i<sizeof(sample);i++){
    uint8_t b=sample[i];
    for(int value=0;value<=255;value++) {
      sample[i]=value;
      if(agenda_read(sample,sizeof(sample),clock_s)){
        assert(s_day.count<=3);
        for(unsigned j=0;j<s_day.count;j++)assert(strlen(e[j].title)<=63);
      }else assert(!s_day.count && !e[0].title[0]);
    }
    sample[i]=b;
  }
  uint8_t full[214]={1,125,26,3,16,3};
  for (int i=0;i<3;i++) {
    uint8_t *r=full+6+i*69;
    r[0]=10+i*20;
    r[2]=20+i*20;
    r[4]=(i<<6)|63;
    memset(r+6,'A'+i,60);
    memcpy(r+66,"\xe2\x82\xac",3);
  }
  assert(agenda_read(full,213,clock_s));
  for (int i=0;i<3;i++) {
    assert(e[i].color==i && e[i].title[0]=='A'+i && strlen(e[i].title)==63);
    assert(!strcmp(e[i].title+60,"\xe2\x82\xac"));
  }
  assert(!agenda_read(full,214,clock_s) && !s_day.count);
  assert(!agenda_read(full,212,clock_s) && !s_day.count);
  full[212]=0xe2; // Invalid trailing multibyte character.
  assert(!agenda_read(full,213,clock_s) && !e[0].title[0]);
  assert(agenda_read(sample,sizeof(sample),clock_s));
  const uint8_t clear[]={0};
  assert(agenda_read(clear,1,clock_s) && !s_day.count && !e[0].title[0]);
  puts("Agenda: 1440 boundaries, overlapping and concurrent events, local dates, expiry, malformed packets OK");
}
