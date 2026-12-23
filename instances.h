// Built-in applications use their original window slot for input. A second
// window keeps an independent view in a spare slot. When it gains focus we
// exchange the two views, including their stacking order and desktop.
typedef struct {
  int app, details, settingsPage, elapsed, running, picture, zoom, panX, panY;
  __typeof__(calc) calc;
  __typeof__(game) game;
  int cwd, trashView, selection, page, items, focusList[COUNT];
  int fileAnchor, filePressed, form, formIndex, pkgView, namePos, nameRu;
  char *notice, typed[256];
  int batchCount, batch[8];
  char line[LINE], history[12][LINE], logbuf[LOG_ROWS][64], draft[LINE];
  int cursor, draftPos, scrollRows, hist, indexh, termRu, waiting;
#ifdef APERTUM_VM
  __typeof__(browser) browser;
#endif
} ExtraView;
static ExtraView extra[N-APP_END];
static int appFor(int id) { return id<APP_END ? id : extra[id-APP_END].app; }
static int extraFor(int a) {
  for (int i=APP_END;i<N;i++) if (win[i].active && appFor(i)==a) return i;
  return -1;
}

#define EXCHANGE(x,y) do { \
  static B tmp[sizeof(x)]; \
  _Static_assert(sizeof(x)==sizeof(y),"matching window state"); \
  memcpy(tmp,&(x),sizeof(x)); memcpy(&(x),&(y),sizeof(x)); memcpy(&(y),tmp,sizeof(x)); \
} while(0)
static void exchangeView(int id) {
  ExtraView *v=&extra[id-APP_END];
#define FIELD(x) EXCHANGE(x,v->x)
  switch (v->app) {
    case FILES:
      FIELD(cwd); FIELD(trashView); FIELD(selection); FIELD(page);
      FIELD(items); FIELD(focusList); FIELD(fileAnchor); FIELD(filePressed);
      FIELD(form); FIELD(formIndex); FIELD(pkgView); FIELD(namePos); FIELD(nameRu);
      FIELD(notice); FIELD(typed); FIELD(batch); FIELD(batchCount);
      break;
    case TERM:
      FIELD(line); FIELD(history); FIELD(logbuf); FIELD(draft);
      FIELD(cursor); FIELD(draftPos); FIELD(scrollRows); FIELD(hist);
      FIELD(indexh); FIELD(termRu); FIELD(waiting);
      break;
    case VIEW: FIELD(picture); FIELD(zoom); FIELD(panX); FIELD(panY); break;
    case HOME: FIELD(details); break;
    case SET: FIELD(settingsPage); break;
    case CALC: FIELD(calc); break;
    case GAMES: FIELD(game); break;
    case TIMER: FIELD(elapsed); FIELD(running); break;
#ifdef APERTUM_VM
    case BROWSER: FIELD(browser); break;
#endif
  }
#undef FIELD
}
static void refreshFolder(void) {
  if (cwd!=ROOT && (!directory(cwd) || hidden(cwd))) {
    cwd=ROOT;
    form=0;
    pkgView=-1;
  }
  if (pkgView>=0 && !okPkg(pkgView)) pkgView=-1;
  listDir();
}

static int promote(int id) {
  if (id<APP_END || !win[id].active) return id;
  int a=appFor(id);
#ifdef APERTUM_VM
  if (a==BROWSER && browserLoading()) netEnd("Cancelled");
#endif
  // Files can reuse a deleted node number in another window. Never
  // carry a rename or a destructive confirmation across a view switch.
  if (a==FILES && form>=2 && form<=4) form=batchCount=0;
  exchangeView(id);
  if (a==FILES) refreshFolder();
  EXCHANGE(win[a],win[id]);
  EXCHANGE(owner[a],owner[id]);
  EXCHANGE(visible[a],visible[id]);
  EXCHANGE(started[a],started[id]);
  if (((savedVisible>>a)^(savedVisible>>id))&1) savedVisible^=(1<<a)|(1<<id);
  for (int i=0;i<N;i++) {
    if (order[i]==a) order[i]=id;
    else if (order[i]==id) order[i]=a;
  }
  return a;
}
#undef EXCHANGE

static void releaseCopy(int a) {
  int id=a>=APP_END ? a : extraFor(a);
  if (id<0) return;
  if (id!=a) promote(id);
  memset(&extra[id-APP_END],0,sizeof(ExtraView));
  win[id]=initialWindow(id);
  title[id]=0;
}
static void newWindow(int a) {
  if (a>=BUILTIN) {
    if (!spawn(installed(((Package *)proc[a].code)->id)))
      notify("Нет свободного процесса");
    return;
  }
  if (a==NOTE) { newfile(); return; }
  if (a==PAINT) {
    if (dirtyArt) saveArt();
    if (!dirtyArt) {
      memset(canvas,0,sizeof canvas);
      undoReady=0;
      artStatus="Новый рисунок";
    }
    openapp(a);
    return;
  }
  if (!win[a].active) { openapp(a); return; }
#ifdef APERTUM_VM
  if (a==BROWSER && browserLoading()) {
    notify("Дождитесь загрузки страницы");
    return;
  }
#endif
  if (extraFor(a)>=0) { notify("Уже открыты два окна"); return; }
  int id=APP_END;
  while (id<N && win[id].active) id++;
  if (id==N) { notify("Закройте одно из дополнительных окон"); return; }
  ExtraView *v=&extra[id-APP_END];
  memset(v,0,sizeof *v);
  v->app=a;
  v->cwd=ROOT;
  v->picture=-1;
  v->zoom=1;
  v->fileAnchor=v->pkgView=v->indexh=-1;
  v->notice="";
  title[id]=title[a];
  win[id]=initialWindow(a);
  win[id].x=clamp(win[a].x+(win[a].x+win[id].w+44<W ? 44 : -52),0,W-win[id].w);
  win[id].y=clamp(win[a].y+42,40,dockY-win[id].h);
  win[id].active=1;
  started[id]=uptime;
  owner[id]=desk;
  openapp(id);
  if (a==TERM) logline("Apertum shell   |   help");
  if (a==GAMES) newGame(0);
  if (a==CALC) calcInput('c');
#ifdef APERTUM_VM
  if (a==BROWSER) browserClose();
#endif
}
