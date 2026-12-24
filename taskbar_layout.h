// The same layout drives drawing, hover, keyboard pins and both mouse buttons.
typedef struct {
  int ids[APP_END], count, left, cell, search, apps;
} Taskbar;
static Taskbar taskbarLayout(void) {
  Taskbar bar={.ids={FILES,NOTE,TERM,SET,CALC,
#ifdef APERTUM_VM
    BROWSER
#else
    VIEW
#endif
  },.count=6};
  for (int id=0;id<APP_END;id++) {
    if (!win[id].active) continue;
    int i=0;
    while (i<bar.count && bar.ids[i]!=id) i++;
    if (i==bar.count) bar.ids[bar.count++]=id;
  }
  bar.cell=min(48,(W-420)/bar.count);
  bar.search=min(174,W-376-bar.cell*bar.count);
  if (bar.search<115) bar.search=44;
  int width=96+bar.search+bar.cell*bar.count;
  bar.left=min((W-width)/2,W-266-width);
  bar.apps=bar.left+96+bar.search;
  return bar;
}
static int barIconX(Taskbar *bar,int app) {
  for (int i=0;i<bar->count;i++)
    if (bar->ids[i]==app) return bar->apps+i*bar->cell;
  return -100;
}
static int barApp(Taskbar *bar,int x) {
  if (x<bar->apps || x>=bar->apps+bar->count*bar->cell) return -1;
  return bar->ids[(x-bar->apps)/bar->cell];
}
