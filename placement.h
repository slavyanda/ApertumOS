// Preserve the user's last floating rectangle across tab changes and snapping.
static void floatWindow(Window *w) {
  w->full=0;
  if (!w->snapped) return;
  w->x=w->restoreX; w->y=w->restoreY;
  w->w=w->restoreW; w->h=w->restoreH;
  w->snapped=0;
}

static void placeWindow(Window *w,int arrow) {
  if (arrow==80) {
    if (!w->full && !w->snapped) w->shown=0;
    else if (w->full) w->full=0;
    else floatWindow(w);
    return;
  }
  if (arrow==72) { w->full=1; return; }
  if (!w->snapped) {
    w->restoreX=w->x; w->restoreY=w->y;
    w->restoreW=w->w; w->restoreH=w->h;
  }
  w->full=0;
  w->snapped=arrow;
  w->w=max(640,(W+(arrow==77))/2);
  w->h=workHeight;
  w->x=arrow==75 ? 0 : W-w->w;
  w->y=0;
}
static int snapEdge(int x,int y) {
  return y<=5 ? 72 : x<=5 ? 75 : x>=W-6 ? 77 : 0;
}
