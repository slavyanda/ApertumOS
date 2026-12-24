#include "service_manager.h"

enum { SERVICE_PANEL=20 };
enum { SVC_NET, SVC_HTTP, SVC_APPS, SVC_AUTOSAVE,
#ifdef APERTUM_NATIVE
       SVC_WEB, SVC_SEARCH, SVC_SHARE,
#endif
       SYSTEM_SERVICES };
static SvcManager svcManager;

static int svcNetEnabled(void) { return svcManager.entries[SVC_NET].info.state==SVC_RUNNING; }
static int svcHttpEnabled(void) { return svcManager.entries[SVC_HTTP].info.state==SVC_RUNNING; }

static void svcClientReset(void) {
  // DHCP belongs to the machine. The current GET and all transport buffers
  // belong to the outgoing session, including asynchronous package downloads.
  if (net.state>READY) netEnd("HTTP request cancelled");
  memset(&tcp,0,sizeof tcp);
  memset(&tls,0,sizeof tls);
  memset(&chain,0,sizeof chain);
  memset(tlsBuffer,0,sizeof tlsBuffer);
  memset(net.host,0,sizeof net.host);
  memset(net.path,0,sizeof net.path);
  memset(net.expectedHash,0,sizeof net.expectedHash);
  net.kind=net.secure=0;
  net.peer=net.port=net.sport=net.qid=0;
}

static void dropSessionWorkers(void);
static void svcSessionReset(void) {
  svcClientReset();
#ifdef APERTUM_NATIVE
  dropSessionWorkers();
  audioSessionReset();
  apuPanelReset();
  settingsPage=0;
#endif
}

static int svcNetwork(int phase) {
  if (phase==SVC_OPEN) {
    if (!ethernetInit()) return SVC_MISSING;
    startDhcp();
  } else if (phase==SVC_CLOSE) {
    // All clients are closed before the adapter. Keep DMA rings allocated.
    ethernetStop();
    memset(&net,0,sizeof net);
  } else return ethernetHealthy()?netPoll():SVC_ERROR;
  return 0;
}

static int svcHttp(int phase) {
  if (phase==SVC_CLOSE) svcClientReset();
  return 0;
}

static int svcApps(int phase) {
  if (phase!=SVC_CLOSE && !userReady()) return SVC_MISSING;
  if (phase!=SVC_POLL) return 0;
  int repaint=schedule();
#ifdef APERTUM_NATIVE
  repaint|=nativeSchedule();
#endif
  return repaint;
}

static int svcAutosave(int phase) {
  if (phase==SVC_CLOSE) return 0;
  if (!mounted) return SVC_MISSING;
  if (currentUid<0) return 0;
  if (phase==SVC_POLL) {
    // Foreground sync, explicit 'sync' and power-off remain independent.
    // Include metadata-only changes, without clearing an unrelated I/O error
    // or issuing a write on an idle volume.
    int i=0;
    while (i<COUNT && !changed[i]) i++;
    if (i==COUNT) {
      // A signed-in profile has a filtered view. Compare physical indexes.
      if (sameView()) return 0;
      Index *image=profileImage();
      if (image && same(image,&lastFs,sizeof fs)) return 0;
    }
    if (!syncVolume()) return SVC_ERROR;
  }
  return 0;
}

#ifdef APERTUM_NATIVE
#include "native_web.h"
#include "search_service.h"
#include "share_service.h"
static void dropSessionWorkers(void) {
  // Clear the parsing stack, not only the data and input pages. The next
  // poll creates a fresh worker before accepting another user's request.
  searchStop(&searchWorker);
  shareAnnounced=-1;
}
static U webJobs, webFailures;
static int webPendingFault;
static int svcWeb(int phase) {
  if (phase==SVC_CLOSE) { webPendingFault=0; return 0; }
  if (!userReady()) return SVC_MISSING;
  if (phase==SVC_POLL && webPendingFault) return SVC_ERROR;
  return 0;
}
static int serviceWebReady(void) {
  return currentUid>=0 && !webPendingFault && svcManager.entries[SVC_WEB].info.state==SVC_RUNNING;
}
static int serviceWebPage(char *out,const B *src,U n,int html) {
  if (!serviceWebReady()) return 0;
  ++webJobs;
  if (nativeWeb(out,src,n,html)) return 1;
  ++webFailures;
  webPendingFault=1; // Report on the next poll, outside the network callback.
  return 0;
}
#endif

static void servicesInit(void) {
  if (!svcRegister(&svcManager,SVC_NET,"net",0,1,svcNetwork) ||
      !svcRegister(&svcManager,SVC_HTTP,"http",1u<<SVC_NET,0,svcHttp) ||
      !svcRegister(&svcManager,SVC_APPS,"apps",0,1,svcApps) ||
      !svcRegister(&svcManager,SVC_AUTOSAVE,"autosave",0,200,svcAutosave)
#ifdef APERTUM_NATIVE
      || !svcRegister(&svcManager,SVC_WEB,"web",0,1,svcWeb)
      || !svcRegister(&svcManager,SVC_SEARCH,"search",0,1,svcSearch)
      || !svcRegister(&svcManager,SVC_SHARE,"share",0,100,svcShare)
#endif
      ) {
    logline("Service registration failed");
    return;
  }
  svcAdvance(&svcManager,runtimeClock,0);
}

static int serviceTick(void) {
  return svcAdvance(&svcManager,runtimeClock,1);
}

static int svcControl(U op,U id,SvcInfo *out) {
  SvcPacket request={{'A','S','C','1'},op,id,{0,0}};
  return svcDispatch(&svcManager,&request,sizeof request,svcAdmin(),runtimeClock,out);
}

static char *svcState[]={ "stopped","waiting","running","backoff","failed","unavailable" };
static char *svcVerb[]={ "status","start","stop","restart" };

static void svcPrint(U id,U operation,int verbose) {
  SvcInfo p;
  if (svcControl(operation,id,&p)!=SVC_OK) {
    logline("Service control requires administrator rights");
    return;
  }
  char row[64];
  copy(row,p.name);
  copy(row+length(row),"  ");
  copy(row+length(row),svcState[p.state]);
  logline(row);
  if (!verbose) return;
  for (U i=0;i<svcManager.count;i++)
    if (p.dependencies & (1u<<i)) {
      copy(row,"Requires  ");
      copy(row+length(row),svcManager.entries[i].info.name);
      logline(row);
    }
  a4Log("Ticks in state  ",runtimeClock-p.since);
  a4Log("Starts          ",p.starts);
  a4Log("Polls           ",p.polls);
  a4Log("Failures        ",p.failures);
#ifdef APERTUM_NATIVE
  if (id==SVC_SEARCH) {
    a4Log("CPL3 worker PID ",searchWorker.pid);
    a4Log("CPL3 requests   ",searchRequests);
    a4Log("Worker faults   ",searchFailures);
  }
  if (id==SVC_WEB) {
    a4Log("CPL3 requests   ",webJobs);
    a4Log("Worker faults   ",webFailures);
  }
#endif
  if (p.state==SVC_BACKOFF) a4Log("Retry in ticks  ",p.due>runtimeClock ? p.due-runtimeClock : 0);
}

static void svcJournal(void) {
  for (U i=0;i<svcManager.used;i++) {
    U index=(svcManager.head+SVC_HISTORY-svcManager.used+i)%SVC_HISTORY;
    SvcEvent e=svcManager.events[index];
    char row[64];
    copy(row,decimal64(e.time));
    copy(row+length(row),"  ");
    copy(row+length(row),svcManager.entries[e.id].info.name);
    copy(row+length(row),e.denied ? " denied " : " ");
    copy(row+length(row),e.denied ? svcVerb[e.denied] : svcState[e.state]);
    logline(row);
  }
}

static int serviceCommand(char *inputLine) {
  if (eq(inputLine,"svc") || eq(inputLine,"svc ui")) {
    menu=0;
    popup=SERVICE_PANEL;
    return 1;
  }
  if (!starts((B *)inputLine,"svc ")) return 0;
  char *cmd=inputLine+4;
  if (eq(cmd,"list") || eq(cmd,"status")) {
    for (U i=0;i<svcManager.count;i++) svcPrint(i,SVC_STATUS,0);
  } else if (eq(cmd,"log")) svcJournal();
  else {
    for (U op=SVC_STATUS;op<=SVC_RESTART;op++) {
      int n=length(svcVerb[op]);
      if (starts((B *)cmd,svcVerb[op]) && cmd[n]==' ') {
        int id=svcLookup(&svcManager,cmd+n+1);
        if (id<0) logline("Unknown service. Try svc list");
        else svcPrint(id,op,1);
        return 1;
      }
    }
    logline("svc ui | svc list | svc log | svc status NAME");
    logline("svc start NAME | svc stop NAME | svc restart NAME");
  }
  return 1;
}

static void servicePanel(int click) {
  static char *label[]={ "Сеть и DHCP", "HTTP и HTTPS", "Приложения", "Автосохранение", "Разбор страниц", "Поиск документов", "Обмен файлами" };
  static char *state[]={ "Остановлена","Ждёт зависимость","Работает","Повтор запуска","Сбой","Недоступна" };
  int extra=64*(SYSTEM_SERVICES-4),x=(W-780)/2,y=max(0,(dockY-440-extra)/2);
  int admin=svcAdmin();
  if (click) {
    if (!hit(x,y,780,440+extra) || hit(x+654,y+18,104,34)) popup=0;
    if (!admin || !popup) return;
  } else {
    surface(x,y,780,440+extra,panel,1);
    uiText(x+30,y+25,white,"Системные службы");
    uiText(x+294,y+25,muted,admin?"Администратор":"Только просмотр");
    button(x+654,y+18,104,"Закрыть",0);
    uiText(x+44,y+67,muted,"Служба");
    uiText(x+294,y+67,muted,"Состояние");
    if (admin) uiText(x+505,y+67,muted,"Управление");
    uiText(x+30,y+364+extra,white,"Служба http зависит от net. Остановка сети прервёт текущую загрузку.");
    uiText(x+30,y+397+extra,muted,"Журнал в терминале   svc log                  Закрыть   Esc");
  }
  for (U i=0;i<svcManager.count;i++) {
    int v=y+94+64*i;
    SvcInfo p;
    if (svcControl(SVC_STATUS,i,&p)!=SVC_OK) return;
    if (click) {
      if (hit(x+494,v+11,110,34)) svcControl(p.wanted ? SVC_STOP : SVC_START,i,&p);
      else if (hit(x+614,v+11,134,34)) svcControl(SVC_RESTART,i,&p);
      continue;
    }
    card(x+20,v,740,56,ink);
    box(x+28,v+11,4,34,p.state==SVC_RUNNING ? mint : p.state==SVC_FAILED ? 0xdf5151 : muted);
    uiText(x+44,v+7,white,label[i]);
    txt(x+44,v+29,muted,p.name);
    uiText(x+294,v+7,white,state[p.state]);
    int n=uiText(x+294,v+29,muted,"Пуски ");
    n=uiText(n,v+29,muted,decimal64(p.starts));
    n=uiText(n,v+29,muted,"   Сбои ");
    uiText(n,v+29,muted,decimal64(p.failures));
    if (admin) {
      button(x+494,v+11,110,p.wanted ? "Остановить" : "Запустить",0);
      button(x+614,v+11,134,"Перезапустить",0);
    }
  }
}
