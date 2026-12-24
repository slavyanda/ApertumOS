// Read-only session metrics. The optional IPC echo only sends back the
// received word to its kernel-identified sender. No file or control rights.
#include "app.h"
__attribute__((section(".entry")))
void start(ApCall *q,ApView *view) {
  ApWord sender=0,word=0,delivered=0;
  for (;;) {
    for (ApWord i=0;i<8;i++) {
      if (call(q,AP_RECEIVE,0,0,0)!=AP_OK || !q->arg[0]) break;
      sender=q->arg[0];
      word=q->arg[1];
      delivered=call(q,AP_SEND,0,sender,word)==AP_OK && q->arg[0];
    }
    zero(view,sizeof *view);
    if (call(q,AP_TOP,0,0,0)!=AP_OK) return;
    const ApSnapshot *list=(const ApSnapshot *)q->data;
    ApRow *r=line(view,0,AP_COLOR_ACCENT);
    add(r,"Память    ");
    number(r,(list->total-list->free)/256);
    add(r," из ");
    number(r,list->total/256);
    add(r," МиБ занято в пуле");
    add(line(view,1,AP_COLOR_DIM),"PID     Режим      Состояние     Шаги       Программа");
    for (ApWord i=0;i<list->count && i<8;++i) {
      const ApProcess *p=&list->tasks[i];
      r=line(view,2+i,p->state==3?AP_COLOR_ALERT:AP_COLOR_TEXT);
      number(r,p->pid);
      pad(r,8); add(r,p->native?"CPL3 C":"CPL3 A1");
      pad(r,19); add(r,p->state==3?"FAULT":p->state==2?"PAUSED":p->state==1?"WAIT":"READY");
      pad(r,33); number(r,p->steps); pad(r,44); add(r,p->name);
    }
    r=line(view,10,AP_COLOR_DIM);
    if (sender) {
      add(r,"IPC  PID ");
      number(r,sender);
      add(r,"    ");
      number(r,word);
      add(r,delivered?"    Echo OK":"    Echo failed");
    } else add(r,"IPC     Отправьте слово на мой PID для проверки связи");
    add(line(view,11,AP_COLOR_DIM),"Шаги   команды A1 или вызовы C     Пробел   обновить");
    show(q,view);
    waitFor(q,50);
  }
}
