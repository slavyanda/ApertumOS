#ifndef APERTUM_NATIVE_DRAG
#define APERTUM_NATIVE_DRAG
// Keep pointer capture tied to the exact process and user. This prevents
// recycled slots and suspended sessions from inheriting input.
static struct {
  U pid,uid,lastPid,lastUid;
  int left,top,firstX,firstY,x,y,dragged;
  L next,lastClick;
} docDrag;

static U docPoint(int x,int y) {
  return APT_POINT|((U)clamp((y-docDrag.top)/24,0,AP_VISIBLE-1)<<8)|
         (U)clamp((x-docDrag.left+4)/9,0,APT_COLS);
}
static void docPress(int a,int x,int y) {
  U pid=proc[a].pid;
  int twice=!keyboard.shift && docDrag.lastPid==pid && docDrag.lastUid==(U)currentUid &&
            runtimeClock-docDrag.lastClick<=48 &&
            mx>=docDrag.firstX-4 && mx<=docDrag.firstX+4 &&
            my>=docDrag.firstY-4 && my<=docDrag.firstY+4;
  docDrag.uid=docDrag.lastUid=currentUid;
  docDrag.pid=pid;
  docDrag.lastPid=twice?0:pid;
  docDrag.left=x;
  docDrag.top=y;
  docDrag.x=docDrag.firstX=mx;
  docDrag.y=docDrag.firstY=my;
  docDrag.dragged=0;
  docDrag.lastClick=runtimeClock;
  docDrag.next=runtimeClock+20;
  nativeInput(a,docPoint(mx,my)|(twice?APT_WORD:keyboard.shift?APT_SHIFT:0));
}
static int docCapture(void) {
  if (!docDrag.pid) return -1;
  int a=front();
  if (lock || menu || dialog || popup || docDrag.uid!=(U)currentUid ||
      a<A1_END || a>=APP_END || proc[a].pid!=docDrag.pid ||
      proc[a].paused || proc[a].halted || !nativePorts[a-A1_END].document.painted) {
    docDrag.lastPid=docDrag.pid=0;
    return -1;
  }
  return a;
}
static int docMotion(int down,int cancel) {
  if (cancel) docDrag.lastPid=docDrag.pid=0;
  int a=docCapture();
  if (a<0) return 0;
  if (mx<docDrag.firstX-3 || mx>docDrag.firstX+3 ||
      my<docDrag.firstY-3 || my>docDrag.firstY+3) {
    docDrag.dragged=1;
    docDrag.lastPid=0;
  }
  if (docDrag.dragged && (mx!=docDrag.x || my!=docDrag.y)) {
    nativeInput(a,docPoint(mx,my)|APT_DRAG|APT_SHIFT);
    docDrag.x=mx;
    docDrag.y=my;
  }
  if (!down) docDrag.pid=0;
  return 1;
}
static void docScrollTick(void) {
  int a=docCapture();
  if (a<0 || !docDrag.dragged || runtimeClock<docDrag.next) return;
  NativePort *p=&nativePorts[a-A1_END];
  if (p->count) return;
  int outside=my<docDrag.top?my-docDrag.top:max(0,my-docDrag.top-24*AP_VISIBLE+1);
  if (!outside) return;
  int step=clamp(outside/32+(outside>0?1:-1),-4,4);
  int limit=max(0,(int)p->view.lines-AP_VISIBLE);
  U first=clamp((int)p->view.first+step,0,limit);
  if (first!=p->view.first) {
    nativeInput(a,AP_SCROLL|first);
    nativeInput(a,docPoint(mx,my)|APT_DRAG|APT_SHIFT);
    docDrag.next=runtimeClock+8;
  }
}
#endif
