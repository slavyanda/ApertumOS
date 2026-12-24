// Each frame has exactly one selected tab. It owns the live geometry,
// visibility and stacking position. Instance IDs can change on promotion,
// so frame identity and tab order travel with the Window, never its slot.
static L nextTab;
static void adoptFrame(Window *to, Window *from) {
  to->x=from->x; to->y=from->y; to->w=from->w; to->h=from->h;
  to->snapped=from->snapped;
  to->restoreX=from->restoreX; to->restoreY=from->restoreY;
  to->restoreW=from->restoreW; to->restoreH=from->restoreH;
  to->full=from->full; to->lift=from->lift;
  to->shown=from->shown; to->saved=from->saved; to->visible=from->visible;
  to->current=1;
  from->shown=from->saved=from->visible=from->current=from->lift=0;
}

static void selectTab(int id, int separate) {
  Window *t=win+id;
  int host=front();
  if (!t->frame) {
    t->tab=++nextTab;
    if (!separate && host>=0 && host!=id && appFor(host)<BUILTIN)
      t->frame=win[host].frame;
    else t->frame=t->tab;
  }
  for (int i=0;i<windowCount;i++) {
    if (i==id || win[i].frame!=t->frame || !win[i].active) continue;
    if (win[i].current) adoptFrame(t,win+i);
    win[i].owner=desk;
  }
  t->current=1;
}

// Switch to the most recently visited sibling in place, including when
// the user closes a tab in a background or minimized frame via F8.
static void leaveTab(int id) {
  if (!win[id].current) return;
  for (int j=windowCount-1;j>=0;j--) {
    int other=order[j];
    if (other==id || !win[other].active || win[other].frame!=win[id].frame) continue;
    adoptFrame(win+other,win+id);
    for (int k=j+1;k<windowCount;k++)
      if (order[k]==id) { order[k]=other; order[j]=id; break; }
    return;
  }
}

// A frame can include each built-in once. Explicit new windows always
// start a separate frame. Sort by creation order, independent of Z order.
static int tabsIn(int id,int *ids) {
  if (!win[id].frame) { ids[0]=id; return 1; }
  int n=0;
  for (int i=0;i<windowCount && n<BUILTIN;i++) {
    if (win[i].frame!=win[id].frame || !win[i].active) continue;
    int j=n++;
    while (j && win[ids[j-1]].tab>win[i].tab) {
      ids[j]=ids[j-1];
      j--;
    }
    ids[j]=i;
  }
  return n;
}

static void activateWindow(int id, int separate) {
  if (id<0 || id>=windowCount || (id>=APP_END && !win[id].active)) return;
  int a=promote(id);
  if (a<BUILTIN) {
    selectTab(a,separate);
    if (a!=recent[0]) {recent[1]=recent[0];recent[0]=a;}
  }
  win[a].owner=desk;
  desktopMode=0;
  if (!win[a].active) win[a].started=uptime;
  win[a].active=1;
  int i=0;
  while (order[i]!=a) i++;
  for (;i<windowCount-1;i++) order[i]=order[i+1];
  order[i]=a;
  if (!win[a].shown && !still) win[a].lift=14;
  win[a].shown=1;
  popup=menu=0;
}
void openapp(int id) { activateWindow(id,0); }
static void openDetached(int id) { activateWindow(id,1); }

// App shortcuts prefer a sibling in this frame, even when a detached
// instance of the same application was the most recently focused copy.
// Explicit IDs from the task manager and "Next window" stay unambiguous.
static int localTab(int app) {
  int host=front();
  if (host>=0 && win[host].frame)
    for (int i=0;i<windowCount;i++)
      if (win[i].active && win[i].frame==win[host].frame && appFor(i)==app)
        return i;
  return -1;
}
static int preferredWindow(int app) {
  int sibling=localTab(app);
  if (sibling>=0) return sibling;
  for (int j=windowCount-1;j>=0;j--) {
    int id=order[j];
    if (win[id].active && win[id].owner==desk && appFor(id)==app) return id;
  }
  return app;
}
static void openLocal(int app) { openapp(preferredWindow(app)); }

static void cycleTab(int id,int reverse) {
  int ids[BUILTIN], n=tabsIn(id,ids);
  for (int i=0;i<n;i++)
    if (ids[i]==id) {
      openapp(ids[(i+(reverse ? n-1 : 1))%n]);
      return;
    }
}
