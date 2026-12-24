#include "scroll_geometry.h"

// A captured thumb owns all samples up to release, even beyond the window.
// Never retain a Window pointer, as the table can grow or reorder its slots.
enum { BAR_NONE, BAR_FILES, BAR_TEXT, BAR_PICKER, BAR_TERM, BAR_WEB,
       BAR_TASKS, BAR_START, BAR_VIEW, BAR_NATIVE };
typedef struct {
  int kind, owner;
  ScrollBar bar;
} ScrollTarget;
static ScrollTarget scrollCapture;
static int scrollGrabY;

static int terminalLines(void) {
  int first=0;
  while (first<LOG_ROWS && !logbuf[first][0]) first++;
  return LOG_ROWS-first;
}

static ScrollTarget windowScroll(int id,int a,int x,int y,int w,int h) {
  int right=x+w-25;
  if (a==FILES && !form && pkgView<0)
    return (ScrollTarget){BAR_FILES,id,scrollBar(right,y+118+(h-420)/2,
             FILE_ROWS*36-2,items,FILE_ROWS,fileViewport())};
  if (a==NOTE) {
    if (note.picking) {
      int ids[COUNT], total=noteList(ids);
      return (ScrollTarget){BAR_PICKER,id,scrollBar(right,y+146,
               NOTE_ROWS*NOTE_ROW-1,total,NOTE_ROWS,note.first)};
    }
    NoteLayout layout=measureNote(w,h);
    int rows=noteRows(h);
    return (ScrollTarget){BAR_TEXT,id,scrollBar(right,y+144,rows*21,layout.count,rows,note.top)};
  }
  if (a==TERM) {
    int rows=termRows(h), total=terminalLines();
    return (ScrollTarget){BAR_TERM,id,scrollBar(right,y+66,rows*26,total,rows,total-rows-scrollRows)};
  }
#ifdef APERTUM_VM
  if (a>=A1_END && a<APP_END) {
    ApView *v=&nativePorts[a-A1_END].view;
    return (ScrollTarget){BAR_NATIVE,id,scrollBar(right,y+118+(h-420)/2,
             AP_VISIBLE*24,v->lines,AP_VISIBLE,v->first)};
  }
  if (a==BROWSER) {
    int limit=browserViewport(w,h), rows=browserRows(h);
    return (ScrollTarget){BAR_WEB,id,scrollBar(right,y+138,h-172,limit+rows,rows,browser.top)};
  }
#endif
  return (ScrollTarget){0};
}

static ScrollTarget panelScroll(void) {
  if (dialog==TASKS) {
    TaskList list=taskList();
    return (ScrollTarget){BAR_TASKS,-1,scrollBar(midX+834,midY+244,
             TASK_ROWS*TASK_ROW,list.total,TASK_ROWS,taskFirst)};
  }
  if (dialog) return (ScrollTarget){0};
  if (menu && !startGrid()) {
    int pages=(startResults()+START_PAGE-1)/START_PAGE;
    return (ScrollTarget){BAR_START,-1,scrollBar((W+START_W)/2-23,H-76-START_H+132,
             54*7-2,pages,1,choice/START_PAGE)};
  }
  if (popup==VIEW_PANEL || popup==ALT_PANEL)
    return (ScrollTarget){BAR_VIEW,-1,scrollBar((W+824)/2-22,(H-414)/2+62,
             212,(viewFrame(-1)+7)/8,1,viewIndex/8)};
  return (ScrollTarget){0};
}

static void paintScroll(ScrollTarget t,int live) {
  ScrollBar b=t.bar;
  if (!b.limit) return;
  int active=t.kind==scrollCapture.kind && t.owner==scrollCapture.owner;
  int over=live && hit(b.x,b.y,SCROLL_WIDTH,b.height);
  int width=active || over ? 10 : 7;
  int left=b.x+(SCROLL_WIDTH-width)/2;
  glass(b.x+2,b.y,14,b.height,7,muted,over ? 66 : 36);
  glass(left,b.y+b.offset,width,b.thumb,width/2,active || over ? mint : muted,256);
}
static void drawWindowScroll(int id,int a,int x,int y,int w,int h) {
  paintScroll(windowScroll(id,a,x,y,w,h),id==front() && !dialog && !menu && !popup);
}
static void drawPanelScroll(void) {
  if (dialog || menu || popup) paintScroll(panelScroll(),1);
}

static void scrollTo(ScrollTarget t,int first) {
  if (!t.bar.limit) return;
  first=clamp(first,0,t.bar.limit);
  int delta=first-t.bar.first;
  if (!delta) return;
  switch (t.kind) {
    case BAR_FILES: fileSetFirst(first); break;
    case BAR_TEXT: note.manual=1; note.top=first; break;
    case BAR_PICKER: note.first=first; noteMove(delta); break;
    case BAR_TERM: scrollRows=t.bar.limit-first; break;
#ifdef APERTUM_VM
    case BAR_NATIVE: nativeInput(t.owner,AP_SCROLL | (U)first); break;
    case BAR_WEB: {
      Window v=win[t.owner];
      browserSetTop(first,v.full ? W : v.w,v.full ? workHeight : v.h);
      break;
    }
#endif
    case BAR_TASKS: taskMove(delta); break;
    case BAR_START: startPage(startResults(),delta); break;
    case BAR_VIEW: viewIndex=first*8; break;
  }
}
static int scrollPress(ScrollTarget target) {
  ScrollBar b=target.bar;
  if (!b.limit || !hit(b.x,b.y,SCROLL_WIDTH,b.height)) return 0;
  if (target.kind==BAR_FILES) fileClickId=-1;
  int page=scrollPage(b,my);
  if (page!=b.first) scrollTo(target,page);
  else {
    scrollCapture=target;
    scrollGrabY=my;
  }
  return 1;
}
static int scrollMotion(int down,int right) {
  ScrollTarget t=scrollCapture;
  if (!t.kind) return 0;
  if (!down) scrollCapture.kind=BAR_NONE;
  ScrollTarget current={0};
  if (!lock && !right) {
    if (t.owner<0) current=panelScroll();
    else if (!dialog && !menu && !popup && front()==t.owner) {
      Window v=win[t.owner];
      current=windowScroll(t.owner,t.owner,v.full ? 0 : v.x,v.full ? 0 : v.y,
                           v.full ? W : v.w,v.full ? workHeight : v.h);
    }
  }
  if (current.kind!=t.kind || current.bar.limit!=t.bar.limit ||
      current.bar.height!=t.bar.height) scrollCapture.kind=BAR_NONE;
  else scrollTo(current,scrollDrag(t.bar,my-scrollGrabY));
  return 1;
}
