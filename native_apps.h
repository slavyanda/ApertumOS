#include "native_calls.h"

NATIVE_EMBED(journal);
NATIVE_EMBED(monitor);
enum { NATIVE_SLOTS=APP_END-A1_END };
static NativeTask nativeTasks[NATIVE_SLOTS];
static NativePort nativePorts[NATIVE_SLOTS];
static U nativeCalls,nativeSwitches,nativeFaults;
static char *nativeTitles[]={"Личный журнал","Чтение","Монитор процессов"};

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
                            nativePorts[a-A1_END].snapshotPages;
    }
    j++;
  }
}

static int nativeRecipient(int a) {
  const NativePort *p=&nativePorts[a-A1_END];
  return currentUid>=0 && p->uid==(U)currentUid && p->caps==nativeRights(p->kind) &&
         (p->caps&AP_RIGHT_IPC);
}

static void nativeRelease(int a) {
  NativeTask *t=&nativeTasks[a-A1_END];
  NativePort *p=&nativePorts[a-A1_END];
  if (p->snapshot) nativeSnapshotSize(p,0);
  nativeDrop(t);
  memset(p,0,sizeof *p);
}

static int nativeLaunch(U kind,int inode) {
  if (!userReady() || currentUid<0 || kind>=NATIVE_KINDS) return 0;
  if (kind==NATIVE_VIEWER && ((U)inode>=INBOX || nodes[inode].type!=TXT || hidden(inode)))
    return 0;
  if (kind==NATIVE_JOURNAL) inode=idByName(ROOT,"journal.txt");
  for (int a=A1_END;a<APP_END;++a) if (!win[a].active) {
    releaseProcess(a);
    NativeTask *t=&nativeTasks[a-A1_END];
    NativePort *p=&nativePorts[a-A1_END];
    NativeImage bin=kind==NATIVE_MONITOR?NATIVE_IMAGE(monitor):NATIVE_IMAGE(journal);
    if (!nativeStart(t,bin)) return 0;
    p->kind=kind;
    p->uid=currentUid;
    p->caps=nativeRights(kind);
    p->inode=inode;
    p->missing=inode<0;
    if (p->caps&AP_RIGHT_READ) {
      if (inode>=0) p->serial=nodeSerial[inode];
      if (!nativeFileLive(p)) {
        nativeRelease(a);
        return 0;
      }
      p->space=t->space;
      t->regs.dx=userVA(AP_FILE_PAGE);
    }
    Process *process=&proc[a];
    process->pid=allocatePid();
    process->priority=2;
    title[a]=nativeTitles[kind];
    win[a].x=midX+106+64*(a-A1_END);
    win[a].y=midY+82+48*(a-A1_END);
    openapp(a);
    return 1;
  }
  return 0;
}

static int nativeCommand(char *s) {
  U kind;
  int i=-1;
  if (eq(s,"journal")) kind=NATIVE_JOURNAL;
  else if (eq(s,"monitor") || eq(s,"top")) kind=NATIVE_MONITOR;
  else if (starts((B *)s,"read ")) { kind=NATIVE_VIEWER; i=resolve(s+5); }
  else if (eq(s,"runtime")) {
    logline(userReady()?"Native x64 / CPL3 / APC1":"Native x64 disabled");
    logCount("Calls       ",nativeCalls);
    logCount("Preemptions ",nativeSwitches);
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
static void nativeKey(int a,int k,char c) {
  U key=AP_SCAN+k;
  if (c) {
    char text[4]={0};
    int pos=0;
    edit(text,&pos,sizeof text,k,c,ru);
    if (pos) key=(B)text[0]|((B)text[1]<<8);
  }
  nativeInput(a,key);
}

static int nativeSchedule(void) {
  if (lock || currentUid<0) return 0;
  int repaint=0;
  for (int a=A1_END;a<APP_END;++a) {
    Process *process=&proc[a];
    if (!win[a].active || process->paused || process->halted || process->wake>runtimeClock)
      continue;
    NativeTask *t=&nativeTasks[a-A1_END];
    NativePort *p=&nativePorts[a-A1_END];
    if (p->uid!=(U)currentUid || !t->space) goto failed;
    ApCall *q=(ApCall *)t->space->data;
    if (p->pending) {
      q->arg[0]=nativeDequeue(p);
      p->pending=0;
    }
    // A compute-bound guest has at most one PIT tick per pass. Requests
    // are also bounded when IRQ0 is not being delivered.
    for (U j=0;j<4*process->priority;++j) {
      int trap=nativeResume(t,1);
      if (trap==NATIVE_QUANTUM) { ++nativeSwitches; break; }
      if (!trap) { closeApp(a); repaint=1; break; }
      if (trap!=NATIVE_CALL) goto failed;
      ++process->steps;
      ++nativeCalls;
      q->result=nativeDispatch(p,process,q);
      if (q->op==AP_PRESENT && q->result==AP_OK) repaint=1;
      if (p->pending || q->op==AP_YIELD) break;
    }
    continue;
  failed:
    a1Disconnect(process);
    nativeRelease(a);
    process->halted=1;
    ++nativeFaults;
    repaint=1;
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
      (p->caps&AP_RIGHT_APPEND)? "Только добавление" : "Только чтение");
  box(x+4,y+25,564,1,light);
  for (int j=0;j<AP_ROWS;++j) {
    ApRow *row=&p->view.row[j];
    if (j==9 && p->kind==NATIVE_JOURNAL) card(x-1,y+29+j*24,552,24,light);
    txt(x+4,y+32+j*24,colors[row->color],clipName(row->text,60));
  }
}
