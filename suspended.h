// One authenticated foreground session. A switch moves ownership of each
// suspended address space, IPC queue, window and view to its own profile.
// Only the BSP calls this code, between scheduler rounds, with no pending
// user ticket. The physical AFS index stays global. The filtered file cache
// is always rebuilt by selectProfile after authentication.
#define DESK_FIELDS(X) \
  X(baseWindows) X(baseOrder) X(win) X(order) X(windowCount) X(windowCapacity) \
  X(desktopMode) X(desk) X(recent) X(autoTheme) X(manualPalette) X(details) \
  X(file) X(pos) X(note) X(cwd) X(trashView) X(selection) X(page) X(items) X(focusList) \
  X(fileAnchor) X(fileShift) X(folderHistory) X(typed) X(namePos) X(form) X(formIndex) \
  X(pkgView) X(pkgPage) X(notice) X(batch) X(batchCount) X(fileClipboard) \
  X(line) X(history) X(logbuf) X(cursor) X(hist) X(indexh) X(draft) X(draftPos) \
  X(scrollRows) X(waiting) X(elapsed) X(running) X(picture) X(zoom) X(panX) X(panY) \
  X(canvas) X(priorCanvas) X(artName) X(artStatus) X(brush) X(radius) X(tool) \
  X(undoReady) X(dirtyArt) X(game) X(browser) X(calc) X(calcKeys) X(calcContexts) X(calcFaults) \
  X(proc) X(userSlots) X(nativeTasks) X(nativePorts) X(nativeCalls) X(nativeSwitches) X(nativeFaults)

typedef struct {
  L start,policy[2];
  U uid;
  char *names[APP_END-BUILTIN];
#define DESK_MEMBER(field) __typeof__(field) field;
  DESK_FIELDS(DESK_MEMBER)
#undef DESK_MEMBER
} SuspendedDesk;
static SuspendedDesk *desks[PROFILE_COUNT];

static int sessionSaved(int uid) {
  return (U)uid<PROFILE_COUNT && desks[uid]!=0;
}
static int anotherSession(void) {
  for (int i=0;i<PROFILE_COUNT;i++) if (desks[i]) return 1;
  return 0;
}
static int reservedPid(U pid) {
  for (int u=0;u<PROFILE_COUNT;u++) if (desks[u])
    for (int a=BUILTIN;a<APP_END;a++)
      if (desks[u]->proc[a].pid==pid) return 1;
  return 0;
}
static void sessionInputReset(void) {
  drag=sizing=fileClickId=-1;
  edgePreview=drawing=deleting=filePressed=fileDouble=held=0;
  scrollCapture=(ScrollTarget){0};
  resetShortcuts();
  titlePress=titleTab=0;
  memset(runText,0,sizeof runText);
  memset(newLogin,0,sizeof newLogin);
  memset(hoverLift,0,sizeof hoverLift);
  runPos=runError=0;
  modal(NONE);
}
static int sessionSuspend(void) {
  if (!profiled() || (U)currentUid>=PROFILE_COUNT || sessionSaved(currentUid) ||
      accountPrompt || streamActive() || !mounted || ioError) return 0;
  SuspendedDesk *saved=windowAlloc(sizeof *saved);
  if (!saved) return 0;
  if (!syncVolume()) { windowFree(saved); return 0; }
  int uid=currentUid;
  saved->uid=uid;
  saved->start=runtimeClock;
  memcpy(saved->policy,publisherChanges,sizeof saved->policy);
  streamForget();
  svcSessionReset();
  sessionInputReset();
  recordedUid=-1;
  memset(&recordedView,0,sizeof recordedView);
  // Dynamic window tables and views are detached, not copied and freed.
  // Pointers to the fixed base arrays become valid again on restoration.
  for (int a=BUILTIN;a<APP_END;a++) {
    saved->names[a-BUILTIN]=title[a];
    title[a]=a<A1_END?"A1":"Native";
  }
#define DESK_PARK(field) memcpy(&saved->field,&field,sizeof field); memset(&field,0,sizeof field);
  DESK_FIELDS(DESK_PARK)
#undef DESK_PARK
  desks[uid]=saved;
  win=baseWindows;
  order=baseOrder;
  windowCapacity=windowCount=APP_END;
  for (int i=0;i<APP_END;i++) {
    order[i]=i;
    win[i]=initialWindow(i);
  }
  recent[0]=recent[1]=fileAnchor=indexh=picture=pkgView=-1;
  brush=11;
  radius=2;
  zoom=1;
  artStatus="Новый рисунок";
  calcInput('c');
  newGame(0);
  logline("Apertum shell Native " NATIVE_VERSION "   |   help");
  accountLogout();
  targetUid=uid;
  return 1;
}

static int sessionRestore(void) {
  if (!sessionSaved(currentUid)) return 0;
  SuspendedDesk *saved=desks[currentUid];
  if (saved->uid!=(U)currentUid) return 0;
  L elapsedTicks=runtimeClock-saved->start;
  sessionInputReset();
  desks[currentUid]=0;
#define DESK_RESUME(field) memcpy(&field,&saved->field,sizeof field);
  DESK_FIELDS(DESK_RESUME)
#undef DESK_RESUME
  for (int a=BUILTIN;a<APP_END;a++) {
    title[a]=saved->names[a-BUILTIN];
    Process *p=proc+a;
    if (p->pid && p->wake && !p->paused && p->wake>saved->start)
      p->wake+=elapsedTicks;
  }

  // A publisher may have been revoked while this profile was away.
  // Verify signed programs using the current policy before any user code,
  // and do not interpret a built-in port as an external package.
  for (int a=BUILTIN;a<APP_END;a++) {
    if (!win[a].active) continue;
    Package *p=(Package *)proc[a].code;
    if (a>=A1_END && p->magic!=APX_MAGIC) continue;
    int id=installed(p->id);
    int k=a>=A1_END;
    if (saved->policy[k]!=publisherChanges[k] ||
        !apsLaunch(id) || !same(p,files[id],sizeof *p)) closeApp(a);
  }
  eraseSecret(saved,sizeof *saved);
  windowFree(saved);
  if (file<0 || file>=INBOX || nodes[file].type!=TXT || hidden(file))
    file=pos=0;
  noteClampCursor();
  refreshFolder();
  return 1;
}
#undef DESK_FIELDS
