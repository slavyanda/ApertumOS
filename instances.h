// The focused instance uses the application's original input state. Each
// inactive instance owns a backing store sized for that application only.
typedef struct {
  int cwd, trashView, selection, page, items, focusList[COUNT];
  int fileAnchor, filePressed, fileShift, form, formIndex, pkgView, namePos;
  char *notice, typed[256];
  int batchCount, batch[COUNT];
  FolderHistory folderHistory;
} FolderView;
typedef struct {
  char line[LINE], history[12][LINE], logbuf[LOG_ROWS][64], draft[LINE];
  int cursor, draftPos, scrollRows, hist, indexh, waiting;
} TerminalView;
typedef struct {
  int details, settingsPage, elapsed, running, picture, zoom, panX, panY;
  __typeof__(calc) calc;
  __typeof__(game) game;
} UtilityView;

static L viewSize(int app) {
  if (app==FILES) return sizeof(FolderView);
  if (app==NOTE) return sizeof(NoteView);
  if (app==TERM) return sizeof(TerminalView);
#ifdef APERTUM_VM
  if (app==BROWSER) return sizeof browser;
#endif
  return sizeof(UtilityView);
}

#define EXCHANGE(x,y) do { \
  static B tmp[sizeof(x)]; \
  _Static_assert(sizeof(x)==sizeof(y),"matching window state"); \
  memcpy(tmp,&(x),sizeof(x)); memcpy(&(x),&(y),sizeof(x)); memcpy(&(y),tmp,sizeof(x)); \
} while(0)
static void exchangeView(int id) {
  int app=appFor(id);
#define FIELD(x) EXCHANGE(x,v->x)
  if (app==FILES) {
    FolderView *v=win[id].view;
    FIELD(cwd); FIELD(trashView); FIELD(selection); FIELD(page);
    FIELD(items); FIELD(focusList); FIELD(fileAnchor); FIELD(filePressed); FIELD(fileShift);
    FIELD(form); FIELD(formIndex); FIELD(pkgView); FIELD(namePos);
    FIELD(notice); FIELD(typed); FIELD(batch); FIELD(batchCount);
    FIELD(folderHistory);
  } else if (app==NOTE) {
    NoteView *v=win[id].view;
    FIELD(file); FIELD(pos); FIELD(note);
    noteClampCursor();
  } else if (app==TERM) {
    TerminalView *v=win[id].view;
    FIELD(line); FIELD(history); FIELD(logbuf); FIELD(draft);
    FIELD(cursor); FIELD(draftPos); FIELD(scrollRows); FIELD(hist);
    FIELD(indexh); FIELD(waiting);
#ifdef APERTUM_VM
  } else if (app==BROWSER) {
    __typeof__(browser) *v=win[id].view;
    EXCHANGE(browser,*v);
#endif
  } else {
    UtilityView *v=win[id].view;
    switch (app) {
      case VIEW: FIELD(picture); FIELD(zoom); FIELD(panX); FIELD(panY); break;
      case HOME: FIELD(details); break;
      case SET: FIELD(settingsPage); break;
      case CALC: FIELD(calc); break;
      case GAMES: FIELD(game); break;
      case TIMER: FIELD(elapsed); FIELD(running); break;
    }
  }
#undef FIELD
}
#undef EXCHANGE
static void refreshFolder(void) {
  if (cwd!=ROOT && (!directory(cwd) || hidden(cwd))) {
    cwd=ROOT;
    form=0;
    pkgView=-1;
    clearRange();
  }
  if (pkgView>=0 && !okPkg(pkgView)) pkgView=-1;
  refreshList();
}

static int promote(int id) {
  if (id<APP_END || id>=windowCount || !win[id].active) return id;
  int a=appFor(id);
#ifdef APERTUM_VM
  if (a==BROWSER && browserLoading()) netEnd("Cancelled");
#endif
  // File nodes can be reused by another window. Drop stale confirmations.
  if (a==FILES) {
    fileClickId=-1;
    if (filePressed) clearRange();
    if (form>=2 && form<=4) form=batchCount=0;
  }
  exchangeView(id);
  if (a==FILES) refreshFolder();
  swapWindows(a,id);
  return a;
}

static void releaseCopy(int a) {
  if (a>=APP_END) {
#ifdef APERTUM_NATIVE
    if (win[a].app==CALC && win[a].view) calcDispose(&((UtilityView *)win[a].view)->calc);
#endif
    removeView(a);
    return;
  }
  if (a>=BUILTIN) return;
  int id=extraFor(a);
  if (id<0) return;
  promote(id);
  removeView(id);
}

// Opening a document from a second Files frame must not replace the
// document being edited in the first. Attach a new editor to this frame.
static int openNoteHere(void) {
  if (front()==FILES && win[NOTE].active && localTab(NOTE)<0) {
    int id=addView(NOTE,viewSize(NOTE));
    if (id<0) { notify("Не хватает памяти для Блокнота"); return 0; }
    openapp(id);
  } else openLocal(NOTE);
  return 1;
}

static void newWindow(int a) {
#ifdef APERTUM_NATIVE
  if (a>=A1_END && a<APP_END) {
    Package *pkg=(Package *)proc[a].code;
    if (pkg->magic==APX_MAGIC) {
      if (!spawn(installed(pkg->id))) notify("Не удалось запустить приложение");
      return;
    }
    NativePort *p=&nativePorts[a-A1_END];
    if (proc[a].halted || (p->kind==NATIVE_VIEWER && !nativeFileLive(p)) ||
        !nativeLaunch(p->kind,p->inode)) notify("Не удалось открыть второе окно");
    return;
  }
#endif
  if (a>=BUILTIN) {
    if (!spawn(installed(((Package *)proc[a].code)->id)))
      notify("Нет свободного процесса");
    return;
  }
  if (a==NOTE && !win[NOTE].active) {
    int j=createNoteFile(trashView ? ROOT : cwd);
    if (j>=0) {
      openDetached(NOTE);
      file=j;
      pos=0;
      note=(NotePicker){0};
    }
    return;
  }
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
  if (!win[a].active) { openDetached(a); return; }
#ifdef APERTUM_VM
  if (a==BROWSER && browserLoading()) {
    notify("Дождитесь загрузки страницы");
    return;
  }
#endif
  int id=addView(a,viewSize(a));
  if (id<0) { notify("Не хватает памяти для нового окна"); return; }
  if (a==NOTE) {
    int j=createNoteFile(nodes[file].parent);
    if (j<0) { removeView(id); return; }
    ((NoteView *)win[id].view)->file=j;
  } else if (a==FILES) {
    FolderView *v=win[id].view;
    v->cwd=ROOT;
    v->fileAnchor=v->pkgView=-1;
    v->notice="";
  } else if (a==TERM) {
    TerminalView *v=win[id].view;
    v->indexh=-1;
  } else if (a==VIEW) {
    UtilityView *v=win[id].view;
    v->picture=-1;
    v->zoom=1;
  }
  win[id].x=clamp(win[a].x+(win[a].x+win[id].w+44<W ? 44 : -52),0,W-win[id].w);
  win[id].y=clamp(win[a].y+42,40,dockY-win[id].h);
  win[id].started=uptime;
  win[id].owner=desk;
  openDetached(id);
  if (a==TERM) logline("Apertum shell   |   help");
  if (a==GAMES) newGame(0);
  if (a==CALC) calcInput('c');
#ifdef APERTUM_VM
  if (a==BROWSER) browserClose();
#endif
}
