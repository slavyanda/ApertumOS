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
  puts("PASS 130 extra windows, growth failure, reuse, promotion and cleanup");
}
