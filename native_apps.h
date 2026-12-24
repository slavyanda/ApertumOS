#include "native_calls.h"
#include "apx_state.h"
_Static_assert(VM_UIDS>=PROFILE_COUNT,"one heap quota for every user");
static U nativeHeap(NativePort *p,ApCall *q) {
  return vmCall(p->space,p->uid,q);
}

static U nativeState(NativePort *p,Process *process,ApCall *q) {
  if (p->kind!=NATIVE_APX_STATE) return AP_DENIED;
  return stateCall((Package *)process->code,p->publisher,q,runtimeClock);
}

NATIVE_EMBED(journal);
NATIVE_EMBED(monitor);
NATIVE_EMBED(finder);
NATIVE_EMBED(graph);
NATIVE_EMBED(talk);
NATIVE_EMBED(editor);
#include "native/search_api.h"
static void searchDispose(NativePort *);
enum { NATIVE_SLOTS=APP_END-A1_END };
_Static_assert(NATIVE_SLOTS<=NATIVE_BATCH,"one ticket per runnable task");
static NativeTask nativeTasks[NATIVE_SLOTS];
static U nativeCalls,nativeSwitches,nativeFaults;
static char *nativeTitles[]={"Личный журнал","Чтение","Монитор процессов","Поиск документов","Графики","Канал связи","Результат задания","Редактор"};

// Include private tables, lazy data, native text and read-only snapshots.
// Shared interpreter, supervisor mappings and shell surfaces are excluded.
static void nativeUsage(ApSnapshot *list) {
  list->online=smpOnline;
  list->protectedCpus=userReady()?userApCount+1:0;
  list->apQuanta=userApSlices;
  list->ioPercent=streamActive()?(U)(stream.done*100/stream.length):~0u;
  U j=0;
  for (int a=BUILTIN;a<APP_END;a++) if (win[a].active) {
    if (a<A1_END) list->privatePages[j]=userResident(userSlots[a-BUILTIN]);
    else {
      NativeTask *t=nativeTasks+(a-A1_END);
      list->privatePages[j]=userResident(t->space)+t->imagePages+
                            nativePorts[a-A1_END].snapshotPages+
                            (nativePorts[a-A1_END].document.draft ? APT_MAP+APT_PAGES : 0)+
                            (nativePorts[a-A1_END].surface.pixels ? APG_PAGES*2 : 0);
    }
    j++;
  }
}

static int nativeRecipient(int a) {
  const NativePort *p=&nativePorts[a-A1_END];
  return currentUid>=0 && p->uid==(U)currentUid && p->caps==nativeRights(p->kind) &&
         (p->caps&AP_RIGHT_IPC);
}

static void unitDetach(int a);
static void nativeRelease(int a) {
  unitDetach(a);
  NativeTask *t=&nativeTasks[a-A1_END];
  NativePort *p=&nativePorts[a-A1_END];
  channelCut(a);
  documentDrop(p);
  searchDispose(p);
  nativeSurfaceDrop(&p->surface,p->space);
  if (p->snapshot) nativeSnapshotSize(p,0);
  nativeDrop(t);
  memset(p,0,sizeof *p);
}

static int nativeCreate(U kind,int inode,const Package *pkg,const char *initial) {
  if (!userReady() || currentUid<0 || kind>NATIVE_APX_CLIENT ||
      ((kind>=NATIVE_APX)!=(pkg!=0))) return 0;
  if (kind==NATIVE_VIEWER && ((U)inode>=INBOX || nodes[inode].type!=TXT || hidden(inode)))
    return 0;
  if (kind==NATIVE_JOURNAL) inode=idByName(ROOT,"journal.txt");
  for (int a=A1_END;a<APP_END;++a) if (!win[a].active) {
    releaseProcess(a);
    NativeTask *t=&nativeTasks[a-A1_END];
    NativePort *p=&nativePorts[a-A1_END];
    NativeImage bin=kind==NATIVE_MONITOR?NATIVE_IMAGE(monitor):NATIVE_IMAGE(journal);
    if (kind==NATIVE_EDITOR) bin=NATIVE_IMAGE(editor);
    if (kind==NATIVE_TALK) bin=NATIVE_IMAGE(talk);
    if (kind==NATIVE_GRAPH) bin=NATIVE_IMAGE(graph);
    if (kind==NATIVE_FINDER) bin=NATIVE_IMAGE(finder);
    if (pkg) bin=(NativeImage){(const B *)(pkg+1),pkg->count};
    if (!nativeStart(t,bin)) return 0;
    if (initial && kind!=NATIVE_REPORT) {
      if ((U)length((char *)initial)>=sizeof t->space->package) { nativeRelease(a);return 0; }
      copy((char *)t->space->package,(char *)initial);
    }
    p->kind=kind;
    p->uid=currentUid;
    p->caps=nativeRights(kind);
    p->space=t->space;
    if ((p->caps&AP_RIGHT_DOCUMENT) && !documentBind(p,inode,t->space)) {
      nativeRelease(a);
      return 0;
    }
    p->inode=inode;
    p->missing=inode<0;
    if (kind==NATIVE_REPORT) {
      U n=initial?length((char *)initial):CAP;
      if (n>=CAP || !nativeSnapshotSize(p,n+1)) { nativeRelease(a);return 0; }
      memcpy(p->snapshot,initial,n);
      for (U j=0;j<n;j++) if (p->snapshot[j]==13 || p->snapshot[j]==9) p->snapshot[j]=32;
      p->reportBytes=n;
    }
    if (p->caps&AP_RIGHT_READ) {
      if (inode>=0) p->serial=nodeSerial[inode];
      if (!nativeFileLive(p)) {
        nativeRelease(a);
        return 0;
      }
      t->regs.dx=userVA(AP_FILE_PAGE);
    }
    Process *process=&proc[a];
    process->pid=allocatePid();
    process->priority=2;
    if (pkg) {
      // Only a copy of the validated manifest is kept for shell identity.
      memcpy(p->publisher,apxPolicy.pin,sizeof p->publisher);
      memcpy(process->code,pkg,sizeof *pkg);
      title[a]=((Package *)process->code)->name;
    } else title[a]=nativeTitles[kind];
    int slot=a-A1_END;
    win[a].x=midX+106+64*(slot%4)+24*(slot/4);
    win[a].y=midY+82+48*(slot%4)+18*(slot/4);
    openapp(a);
    return 1;
  }
  return 0;
}

static int nativeLaunch(U kind,int inode) {
  return kind<NATIVE_KINDS && nativeCreate(kind,inode,0,0);
}
// spawn() has just verified the complete record against the administrator's
// native key. Do not start external code without a working preemption timer.
static int nativeLaunchPackage(int id) {
  const Package *p=(const Package *)files[id];
  U kind=(p->rights&AP_RIGHT_CLIENT)?NATIVE_APX_CLIENT:
         (p->rights&AP_RIGHT_CHANNEL)?NATIVE_APX_CHANNEL:
         (p->rights&AP_RIGHT_GRAPHICS)?NATIVE_APX_GRAPHICS:
         (p->rights&AP_RIGHT_STATE)?NATIVE_APX_STATE:
         (p->rights&AP_RIGHT_IPC)?NATIVE_APX_IPC:NATIVE_APX;
  if (p->magic!=APX_MAGIC || p->rights!=nativeRights(kind) ||
      !userReady() || !apDelay(1)) return 0;
  return nativeCreate(kind,-1,p,0);
}
static int findDocuments(char *term) {
  U n=length(term);
  return n<=APD_TERM && nativeText((const B *)term,n,0) &&
         nativeCreate(NATIVE_FINDER,-1,0,term);
}
static int channelCommand(char *s) {
  if (eq(s,"links")) {
    U count=0;
    for (int a=A1_END;a<APP_END;a++) {
      int b=channelPeer(a);
      if (b<=a) continue;
      char row[64];
      copy(row,decimal64(proc[a].pid));
      copy(row+length(row)," <-> ");
      copy(row+length(row),decimal64(proc[b].pid));
      logline(row);
      count++;
    }
    logCount("Channels  ",count);
    return 1;
  }
  if (!starts((B *)s,"link ") && !starts((B *)s,"unlink ")) return 0;
  char input[LINE];
  copy(input,s);
  char *t=input;
  int cut=eq(word(&t),"unlink");
  int a=channelIndex(decimal(word(&t)));
  int success=0;
  if (cut) success=!*t && channelCut(a);
  else {
    int b=channelIndex(decimal(word(&t)));
    success=!*t && channelPair(a,b);
  }
  logline(success?(cut?"Channel closed":"Channel connected"):"Need free channel endpoints in this session");
  return 1;
}
#include "fresh_output.h"
static int documentSaveAs(int pid,char *target) {
  if (pid<=0 || lock || currentUid<0) return 0;
  for (int a=A1_END;a<APP_END;a++) if (win[a].active && proc[a].pid==(U)pid) {
    NativePort *p=&nativePorts[a-A1_END];
    NativeDocument *d=&p->document;
    U n=d->marks.bytes,dir,serial;
    char name[256];
    return p->uid==(U)currentUid && (p->caps&AP_RIGHT_DOCUMENT) &&
           d->painted && d->draft && n<CAP && documentText(d->draft,n) &&
           freshTarget(target,&dir,&serial,name) && freshWrite(dir,serial,name,d->draft,n);
  }
  return 0;
}
static int nativeDocumentCommand(char *s) {
  if (starts((B *)s,"saveas ")) {
    char buffer[LINE];
    copy(buffer,s+7);
    char *t=buffer;
    int pid=decimal(word(&t));
    logline(documentSaveAs(pid,t)?"Draft copied":"Use saveas PID NEWFILE");
    return 1;
  }
  if (eq(s,"edit") || starts((B *)s,"edit ")) {
    int i=s[4]?resolve(s+5):file;
    if (!nativeLaunch(NATIVE_EDITOR,i)) logline("Select an editable text file or close a window");
    return 1;
  }
  int write=starts((B *)s,"editwith ");
  if (!write && !starts((B *)s,"openwith ")) return 0;
  char buffer[LINE];
  copy(buffer,s+9);
  char *t=buffer;
  int id=installed(word(&t));
  U kind=write?NATIVE_APX_WRITER:NATIVE_APX_READER;
  if (*t && apsLaunch(id) && userReady() && apDelay(1)) {
    Package *p=(Package *)files[id];
    if (p->magic==APX_MAGIC && p->rights==nativeRights(kind) &&
        nativeCreate(kind,resolve(t),p,0)) return 1;
  }
  logline("Use openwith APP FILE or editwith APP FILE");
  return 1;
}
static void requestClose(int a) {
  if (a>=A1_END && a<APP_END && nativePorts[a-A1_END].document.dirty) {
    modal(DISCARD_DRAFT);
    selected=a;
    return;
  }
  closeApp(a);
}
static int nativeCommand(char *s) {
  if (nativeDocumentCommand(s)) return 1;
  if (channelCommand(s)) return 1;
  U kind;
  int i=-1;
  if (eq(s,"find") || starts((B *)s,"find ")) {
    if (!findDocuments(s[4]?s+5:s+4)) logline("Search unavailable / use at most 96 bytes");
    return 1;
  }
  if (eq(s,"plot") || starts((B *)s,"plot ")) {
    if (length(s+4)>49 || !nativeCreate(NATIVE_GRAPH,-1,0,s[4]?s+5:s+4))
      logline("Plot unavailable / use at most 48 characters");
    return 1;
  }
  if (eq(s,"talk")) kind=NATIVE_TALK;
  else if (eq(s,"journal")) kind=NATIVE_JOURNAL;
  else if (eq(s,"monitor") || eq(s,"top")) kind=NATIVE_MONITOR;
  else if (starts((B *)s,"read ")) { kind=NATIVE_VIEWER; i=resolve(s+5); }
  else if (eq(s,"runtime")) {
    logline(userReady()?"Native x64 / CPL3 / APC1":"Native x64 disabled");
    logCount("Calls       ",nativeCalls);
    logCount("Preemptions ",nativeSwitches);
    logCount("AP calls    ",nativeApSlices);
    logCount("AP preempt  ",nativeApSwitches);
    logCount("Calculator keys  ",calcKeys);
    logCount("Calculators      ",calcContexts);
    logCount("Faults      ",nativeFaults+calcFaults);
    return 1;
  } else return 0;
  if (!nativeLaunch(kind,i)) logline("Cannot launch / file unavailable / no process slot");
  return 1;
}

static void nativeInput(int a,U key) {
  Process *process=&proc[a];
  if (process->paused || process->halted) return;
  NativePort *p=&nativePorts[a-A1_END];
  nativeQueue(p,key);
  if (p->pending) process->wake=0;
}
static void nativeKey(int a,int k,char c,int ctrl,int shift) {
  U key=AP_SCAN+k;
  if (nativePorts[a-A1_END].caps&AP_RIGHT_DOCUMENT) {
    if (ctrl) { key|=APT_CONTROL;c=0; }
    if (shift && !c) key|=APT_SHIFT;
  }
  if (c) {
    char text[4]={0};
    int pos=0;
    edit(text,&pos,sizeof text,k,c,ru);
    if (pos) key=(B)text[0]|((B)text[1]<<8);
  }
  nativeInput(a,key);
}

static void nativeHalt(int a) {
  a1Disconnect(proc+a);
  nativeRelease(a);
  proc[a].halted=1;
  ++nativeFaults;
}

static int nativeSchedule(void) {
  if (lock || currentUid<0) return 0;
  int repaint=0;
  U ready=0;
  for (U i=0;i<NATIVE_SLOTS;i++) {
    int a=A1_END+i;
    Process *process=&proc[a];
    if (!win[a].active || process->paused || process->halted || process->wake>runtimeClock)
      continue;
    NativeTask *t=nativeTasks+i;
    NativePort *p=nativePorts+i;
    if (p->uid!=(U)currentUid || !t->space) {
      nativeHalt(a);
      repaint=1;
      continue;
    }
    if (p->pending) {
      ApCall *q=(ApCall *)t->space->data;
      q->arg[0]=nativeDequeue(p);
      p->pending=0;
    }
    ready|=1u<<i;
  }
  // Serve requests in slot order after every round, so a busy program
  // cannot consume all its synchronous calls before its neighbour runs.
  for (U round=1;ready && round<=16;round++) {
    int traps[NATIVE_SLOTS];
    nativeRunGroup(nativeTasks,ready,traps,1);
    U next=0;
    for (U i=0;i<NATIVE_SLOTS;i++) if (ready&(1u<<i)) {
      int a=A1_END+i;
      int trap=traps[i];
      if (trap==NATIVE_QUANTUM) { ++nativeSwitches; continue; }
      if (!trap) { closeApp(a); repaint=1; continue; }
      if (trap!=NATIVE_CALL) { nativeHalt(a); repaint=1; continue; }
      Process *process=proc+a;
      NativePort *p=nativePorts+i;
      ApCall *q=(ApCall *)nativeTasks[i].space->data;
      ++process->steps;
      ++nativeCalls;
      q->result=nativeDispatch(p,process,q);
      if (q->result==AP_OK && (q->op==AP_PRESENT || q->op==AP_DOC_PAINT || q->op==AP_BLIT ||
          q->op==AP_SURFACE_CREATE || q->op==AP_SURFACE_DROP)) repaint=1;
      if (q->op==AP_BLIT && q->result==AP_OK) continue;
      if (!p->pending && q->op!=AP_YIELD && round<4u*process->priority)
        next|=1u<<i;
    }
    ready=next;
  }
  return repaint;
}
static void nativeWindow(int a,int x,int y) {
  Process *process=&proc[a];
  NativePort *p=&nativePorts[a-A1_END];
  card(x-10,y-7,594,333,ink);
  U colors[]={white,muted,mint,0xd54732};
  int end=txt(x+4,y+2,muted,"PID ");
  end=txt(end,y+2,mint,num(process->pid));
  txt(end,y+2,muted,"    x86-64    /    CPL3");
  if (process->halted) {
    txt(x+4,y+55,0xd54732,"Программа остановлена. Закройте окно и откройте заново.");
    return;
  }
  txt(x+332,y+2,process->paused?0xd54732:muted,process->paused?"Пауза  /  F8":
      p->caps&AP_RIGHT_DOCUMENT?(p->document.writable?
        (p->document.dirty?"Черновик  /  Ctrl+S":"Один документ  /  запись"):"Документ  /  только чтение"):
      p->caps&AP_RIGHT_GRAPHICS?"Графическое окно":
      p->caps&AP_RIGHT_CHANNEL?"Канал по запросу  /  APM1":
      p->kind==NATIVE_FINDER?"Личные документы":
      p->kind==NATIVE_APX?"Окно и клавиши":
      p->kind==NATIVE_APX_CLIENT?"Подключение к личной службе":
      p->kind==NATIVE_APX_STATE?"Личные данные программы":
      p->kind==NATIVE_APX_IPC?"Окно, клавиши и IPC":
      (p->caps&AP_RIGHT_APPEND)? "Только добавление" : "Только чтение");
  box(x+4,y+25,564,1,light);
  if (p->surface.front) {
    int left=x+4,top=y+56;
    int begin=max(0,-left),endX=min(APG_W,(int)W-left);
    if (begin<endX) for (int j=max(0,-top);j<min(APG_H,(int)H-top);j++)
      memcpy(buf[top+j]+(left+begin),p->surface.front+j*APG_W+begin,(endX-begin)*4);
  }
  for (int j=0;j<AP_ROWS;++j) {
    if (p->surface.front && j && j<AP_ROWS-1) continue;
    ApRow *row=&p->view.row[j];
    if (j==9 && (p->kind==NATIVE_JOURNAL || p->kind==NATIVE_TALK)) card(x-1,y+29+j*24,552,24,light);
    int left=x+4,top=y+32+j*24;
    if (p->document.painted && j>=1 && j<=AP_VISIBLE) {
      ApMarks *m=&p->document.marks;
      ApSpan span=m->selection[j-1];
      if (span.to>span.from) box(left+span.from*9,top-2,(span.to-span.from)*9,22,
                                  palette?0x494768:0xbad9fa);
      if (m->caretRow==(U)j-1) box(left+m->caretColumn*9,top-1,1,20,mint);
    }
    txt(left,top,colors[row->color],clipName(row->text,60));
  }
}
