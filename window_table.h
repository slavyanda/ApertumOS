// Built-in applications and A1 processes have stable IDs. Additional
// windows grow the table without moving the IDs used by the desktop.
// The stacking order is a permutation of [0, windowCount), including holes.
typedef struct {
  int x, y, shown, full, active, w, h, lift;
  int owner, visible, saved, started, number, app;
  L frame, tab;
  int current;
  int snapped, restoreX, restoreY, restoreW, restoreH;
  void *view;
} Window;
static Window baseWindows[APP_END], *win = baseWindows;
static int baseOrder[APP_END], *order = baseOrder;
static int windowCount = APP_END, windowCapacity = APP_END;

static Window initialWindow(int i) {
  return (Window){
    .x = i==FILES ? W-828 : midX + 192 + (i % 5) * 32,
    .y = midY + 132 + (i % 5) * 28,
    .w = i==FILES ? 800 : 640, .h = 420, .app = i,
    .number = i<BUILTIN ? 1 : 0
  };
}
static int appFor(int id) { return id < APP_END ? id : win[id].app; }
static char *windowTitle(int id) { return title[appFor(id)]; }
static int extraFor(int app) {
  // Closing a primary window should keep the most recently used copy.
  for (int j=windowCount-1; j>=0; --j) {
    int id=order[j];
    if (id>=APP_END && win[id].active && win[id].app==app) return id;
  }
  return -1;
}

static int resizeWindowTable(int capacity) {
  Window *next=baseWindows;
  int *stack=baseOrder;
  if (capacity!=APP_END) {
    // One allocation makes growth atomic on allocation failure.
    next=windowAlloc((L)capacity * (sizeof *win + sizeof *order));
    if (!next) return 0;
    stack=(int *)(next+capacity);
  }
  memcpy(next,win,(L)windowCount * sizeof *win);
  memcpy(stack,order,(L)windowCount * sizeof *order);
  if (win!=baseWindows) windowFree(win);
  win=next;
  order=stack;
  windowCapacity=capacity;
  return 1;
}

// Do not retain pointers into win/order across calls to this function.
static int addView(int app, L size) {
  int id=APP_END, number=1;
  for (int i=0;i<windowCount;i++) {
    if (win[i].active && win[i].app==app && win[i].number>=number)
      number=win[i].number+1;
  }
  while (id<windowCount && win[id].active) id++;
  void *view=windowAlloc(size);
  if (!view) return -1;
  if (id==windowCapacity &&
      (windowCapacity>__INT_MAX__/2 || !resizeWindowTable(2*windowCapacity))) {
    windowFree(view);
    return -1;
  }
  if (id==windowCount) order[windowCount++]=id;
  win[id]=initialWindow(app);
  win[id].active=1;
  win[id].view=view;
  win[id].number=number;
  return id;
}

// Promote the selected instance without changing its stacking position.
// The backing allocation belongs to the extra slot, not the visible window.
static void swapWindows(int a,int id) {
  Window old=win[a];
  win[a]=win[id];
  old.view=win[a].view;
  win[a].view=0;
  win[id]=old;
  for (int i=0;i<windowCount;i++) {
    if (order[i]==a) order[i]=id;
    else if (order[i]==id) order[i]=a;
  }
}

static void removeView(int id) {
  if (id<APP_END || id>=windowCount || !win[id].view) return;
  windowFree(win[id].view);
  win[id]=(Window){0};
  int old=windowCount;
  while (windowCount>APP_END && !win[windowCount-1].active) windowCount--;
  if (old==windowCount) return;
  int kept=0;
  for (int i=0;i<old;i++)
    if (order[i]<windowCount) order[kept++]=order[i];
  if (windowCount==APP_END) resizeWindowTable(APP_END);
  else if (windowCount<=windowCapacity/4)
    resizeWindowTable(windowCapacity/2); // shrinking failure is harmless
}
