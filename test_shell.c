// Pure layout and calendar checks for the same helpers used by the desktop.
#include <assert.h>
#include <stdio.h>
#define APERTUM_VM 1
enum { HOME, FILES, NOTE, TERM, SET, TIMER, CALC, PAINT, VIEW, GAMES, BROWSER, APP_END=19 };
static int W,workHeight;
static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
typedef struct {
  int x,y,w,h,active,full,shown,snapped,restoreX,restoreY,restoreW,restoreH;
} Window;
static Window win[APP_END];
#include "taskbar_layout.h"
#include "placement.h"
#include "calendar.h"

static void layout(void) {
  for (int i=0;i<APP_END;i++) win[i].active=0;
  for (int n=0;n<=APP_END;n++) {
    Taskbar t=taskbarLayout();
    assert(t.count>=6 && t.count<=APP_END && t.cell>=30);
    assert(t.left>=0 && t.apps==t.left+96+t.search);
    assert(t.apps+t.count*t.cell<=W-260);
    assert(barApp(&t,t.apps-1)<0 && barApp(&t,t.apps+t.count*t.cell)<0);
    for (int i=0;i<t.count;i++) {
      int id=t.ids[i],x=barIconX(&t,id);
      assert((i<6 || win[id].active) && x==t.apps+t.cell*i);
      assert(barApp(&t,x)==id && barApp(&t,x+t.cell-1)==id);
    }
    for (int i=0;i<n;i++) assert(barIconX(&t,i)>=t.apps);
    if (n<APP_END) win[n].active=1;
  }
}
static void snap(void) {
  Window t={.x=61,.y=30,.w=712,.h=449,.shown=1};
  assert(!snapEdge(10,20));
  placeWindow(&t,snapEdge(0,20));
  assert(t.x==0 && t.y==0 && t.w>=640 && t.h==workHeight);
  placeWindow(&t,snapEdge(W-2,20));
  assert(t.x+t.w==W && t.y==0);
  placeWindow(&t,snapEdge(123,0));
  assert(t.full);
  placeWindow(&t,80);
  assert(!t.full && t.snapped && t.shown);
  placeWindow(&t,80);
  assert(!t.snapped && t.shown && t.x==61 && t.y==30 && t.w==712 && t.h==449);
  placeWindow(&t,80);
  assert(!t.shown);
}
int main(void) {
  int day=5,days=0;
  for (int i=0;i<1200;i++) {
    assert(firstWeekday(i)==day);
    int n=monthLength(i);
    assert(n>=28 && n<=31);
    days+=n;
    day=(day+n)%7;
  }
  assert(days==36525 && monthLength(1)==29 && monthLength(13)==28);
  assert(firstWeekday(24*12)==0 && firstWeekday(26*12+11)==1);
  for (W=1024;W<=3840;W++) {
    workHeight=W*9/16-56;
    layout();
    snap();
  }
  puts("PASS taskbar hitboxes and snapping at 2817 widths, all 1200 RTC months");
}
