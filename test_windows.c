// Exercise the shared window table with deterministic allocation failures.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned long long L;
enum { W=1280, midX=128, midY=16 };
enum { HOME, FILES, TERM, BUILTIN, APP_END=BUILTIN+4 };
static char *title[APP_END] = {[FILES]="Files",[TERM]="Terminal"};
static int blocks, fail;
static void *windowAlloc(L bytes) {
  if (fail && !--fail) return NULL;
  void *p=calloc(1,bytes);
  assert(p);
  blocks++;
  return p;
}
static void windowFree(void *p) {
  assert(p && blocks);
  blocks--;
  free(p);
}
#include "window_table.h"

static int desk, desktopMode, uptime, still, popup, menu, recent[2];
static int front(void) {
  for (int j=windowCount-1;j>=0;j--)
    if (win[order[j]].shown) return order[j];
  return -1;
}
static int promote(int id) {
  if (id<APP_END) return id;
  int app=appFor(id);
  swapWindows(app,id);
  return app;
}
#include "tabs.h"

static void testTabs(void) {
  int ids[BUILTIN];
  openapp(FILES);
  L group=win[FILES].frame;
  win[FILES].x=83; win[FILES].w=970; win[FILES].full=1;
  openapp(TERM);
  assert(front()==TERM && win[TERM].x==83 && win[TERM].w==970 && win[TERM].full);
  assert(!win[FILES].shown && !win[FILES].current && win[FILES].active);
  openapp(HOME);
  assert(tabsIn(HOME,ids)==3 && ids[0]==FILES && ids[1]==TERM && ids[2]==HOME);
  cycleTab(HOME,0);
  assert(front()==FILES);
  cycleTab(FILES,1);
  assert(front()==HOME);
  int id=addView(TERM,64);
  openDetached(id);
  assert(front()==TERM && win[HOME].shown && win[TERM].frame!=group);
  assert(tabsIn(TERM,ids)==1 && tabsIn(HOME,ids)==3 && ids[1]==id);
  win[TERM].x=6;
  openapp(HOME);
  assert(localTab(TERM)==id);
  openLocal(TERM); // switch to the tab, not the standalone instance
  assert(front()==TERM && win[TERM].x==83 && win[id].x==6 && win[id].shown);
  win[TERM].full=0;
  leaveTab(TERM);
  win[TERM]=initialWindow(TERM);
  promote(id);
  removeView(id);
  assert(front()==HOME && win[TERM].x==6 && !win[HOME].full && win[TERM].shown);
  assert(tabsIn(HOME,ids)==2 && ids[1]==HOME && !blocks);
  win[HOME].shown=0;
  leaveTab(HOME);
  win[HOME]=initialWindow(HOME);
  assert(!win[FILES].shown && win[FILES].current && front()==TERM);
  openapp(FILES);
  assert(win[FILES].x==83 && win[FILES].w==970 && front()==FILES);
  openapp(HOME);
  desk=1;
  openapp(FILES);
  assert(win[HOME].owner==1 && !win[HOME].shown && win[FILES].owner==1);
  openapp(BUILTIN);
  assert(!win[BUILTIN].frame && win[FILES].shown && front()==BUILTIN);
  puts("PASS shared frame geometry, stable tabs, promotion, close, minimize and desktops");
}

static void checkOrder(void) {
  int seen[256]={0};
  assert(windowCount>=APP_END && windowCount<=windowCapacity && windowCount<=256);
  for (int i=0;i<windowCount;i++) {
    int id=order[i];
    assert(id>=0 && id<windowCount && !seen[id]++);
    if (id>=APP_END) assert(win[id].active==!!win[id].view);
    else assert(!win[id].view);
  }
}

int main(void) {
  for (int i=0;i<APP_END;i++) {
    win[i]=initialWindow(i);
    order[i]=i;
  }
  win[TERM].active=1;
  for (int failure=1;failure<=2;failure++) {
    fail=failure;
    assert(addView(TERM,64)==-1 && !blocks && windowCount==APP_END);
    checkOrder();
  }
  for (int n=1;n<=130;n++) {
    if (windowCount==windowCapacity) {
      int oldBlocks=blocks;
      fail=2;
      assert(addView(TERM,64)==-1 && oldBlocks==blocks);
      checkOrder();
    }
    int id=addView(TERM,64);
    assert(id==APP_END+n-1 && win[id].number==n+1);
    win[id].saved=n%2;
    win[id].owner=n%3;
    *(int *)win[id].view=n;
    checkOrder();
  }
  assert(extraFor(TERM)==windowCount-1);
  // A pin should bring up the newest local copy, even when the primary
  // slot is on another desktop and a different app has focus.
  for (desk=0;desk<3;desk++) {
    int selected=preferredWindow(TERM);
    assert(selected>=APP_END && win[selected].owner==desk);
    for (int i=selected+1;i<windowCount;i++) assert(win[i].owner!=desk);
  }
  desk=0;
  int high=APP_END+100;
  void *backing=win[high].view;
  swapWindows(TERM,high);
  assert(win[TERM].saved && win[TERM].number==102 && win[TERM].owner==2);
  assert(!win[TERM].view && win[high].view==backing);
  assert(order[high]==TERM && order[TERM]==high);
  swapWindows(TERM,high);
  for (int id=APP_END;id<windowCount;id++) {
    assert(*(int *)win[id].view==id-APP_END+1);
    if ((id-APP_END)%3==0) removeView(id);
  }
  int id=addView(FILES,64);
  assert(id==APP_END && !*(int *)win[id].view && !strcmp(windowTitle(id),"Files"));
  checkOrder();
  fail=1; // Even if downsizing fails, every remaining entry is usable.
  for (int i=windowCount-1;i>=APP_END;i--) {
    removeView(i);
    checkOrder();
  }
  assert(!fail && !blocks && windowCount==APP_END && win==baseWindows && order==baseOrder);
  // A closed primary has already been reset. Its inactive slot still owns
  // the backing allocation after the most recent copy has been promoted.
  id=addView(TERM,64);
  win[TERM]=initialWindow(TERM);
  swapWindows(TERM,id);
  removeView(id);
  assert(!blocks && win[TERM].active && win[TERM].number==2);
  checkOrder();
  for (int i=0;i<APP_END;i++) win[i]=initialWindow(i);
  testTabs();
  checkOrder();
  puts("PASS 130 extra windows, growth failure, reuse, promotion and cleanup");
}
