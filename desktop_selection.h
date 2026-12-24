// Fixed desktop shortcuts. Both the cursor and the range anchor are indices
// into the icon column. The Live installer is absent on installed systems.
enum {
  SHORTCUT_COUNT =
#ifdef APERTUM_INSTALLER
    6,
#else
    5,
#endif
  SHORTCUT_ALL = (1u << SHORTCUT_COUNT) - 1
};
typedef struct { int x,y,w,h; } ShortcutRect;
typedef struct { unsigned bits; int cursor,anchor; } ShortcutSet;
typedef struct {
  ShortcutSet before;
  int pressed,moved,x,y,ctrl,shift;
  ShortcutRect area;
} ShortcutDrag;

static ShortcutRect shortcutTile(int i) {
  return (ShortcutRect){6,14+94*i,116,86};
}
static int shortcutFirst(unsigned bits) {
  for (int i=0;i<SHORTCUT_COUNT;i++) if (bits & (1u<<i)) return i;
  return -1;
}
static void shortcutChoose(ShortcutSet *s,int i,int ctrl,int shift) {
  unsigned bit=1u<<i;
  if (shift && s->anchor>=0) {
    unsigned range=0;
    for (int j=min(i,s->anchor);j<=max(i,s->anchor);j++) range|=1u<<j;
    s->bits=ctrl ? s->bits|range : range;
  } else {
    s->bits=ctrl ? s->bits^bit : bit;
    s->anchor=i;
  }
  s->cursor=i;
}

static void shortcutBegin(ShortcutDrag *d,ShortcutSet *s,int x,int y,int ctrl,int shift) {
  *d=(ShortcutDrag){.before=*s,.pressed=1,.x=x,.y=y,.ctrl=ctrl,.shift=shift};
  if (!ctrl && !shift) *s=(ShortcutSet){0,-1,-1};
}
static void shortcutMove(ShortcutDrag *d,ShortcutSet *s,int x,int y,unsigned visible) {
  ShortcutRect r={min(x,d->x),min(y,d->y),max(x,d->x)-min(x,d->x)+1,max(y,d->y)-min(y,d->y)+1};
  if (!d->moved && r.w<=4 && r.h<=4) return;
  d->moved=1;
  d->area=r;
  unsigned touched=0;
  for (int i=0;i<SHORTCUT_COUNT;i++) {
    ShortcutRect t=shortcutTile(i);
    if (r.x<t.x+t.w && r.x+r.w>t.x && r.y<t.y+t.h && r.y+r.h>t.y)
      touched|=1u<<i;
  }
  // Always start from the original selection, including on reverse moves.
  touched&=visible;
  s->bits=d->ctrl ? d->before.bits^touched : d->shift ? d->before.bits|touched : touched;
  s->cursor=s->anchor=shortcutFirst(s->bits);
}
