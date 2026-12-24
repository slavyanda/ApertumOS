// The same integer geometry is used to paint, hit-test and drag. Coordinates
// are pixels, positions are logical rows (or pages for a paginated grid).
enum { SCROLL_WIDTH=18, SCROLL_MIN=26 };
typedef struct {
  int x, y, height, visible, limit, first, offset, thumb;
} ScrollBar;

static ScrollBar scrollBar(int x,int y,int height,int total,int visible,int first) {
  if (visible<=0 || total<=visible || height<=SCROLL_MIN) return (ScrollBar){0};
  int limit=total-visible;
  first=clamp(first,0,limit);
  int thumb=clamp((long long)height*visible/total,SCROLL_MIN,height-1);
  int offset=((long long)(height-thumb)*first+limit/2)/limit;
  return (ScrollBar){x,y,height,visible,limit,first,offset,thumb};
}

static int scrollPage(ScrollBar bar,int y) {
  int step=y<bar.y+bar.offset ? -1 : y>=bar.y+bar.offset+bar.thumb;
  return clamp(bar.first+step*bar.visible,0,bar.limit);
}

// Preserve sub-pixel positions on long documents when the pointer is
// released without motion. The end stops must always remain reachable.
static int scrollDrag(ScrollBar start,int delta) {
  if (!start.limit || !delta) return start.first;
  int travel=start.height-start.thumb;
  int offset=start.offset+delta;
  if (offset<=0) return 0;
  if (offset>=travel) return start.limit;
  return ((long long)offset*start.limit+travel/2)/travel;
}
