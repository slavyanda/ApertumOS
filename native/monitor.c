// Read-only session metrics. The optional IPC echo only sends back the
// received word to its kernel-identified sender. No file or control rights.
#include "app.h"
__attribute__((section(".entry")))
void start(ApCall *q,ApView *view) {
  ApWord sender=0,word=0,delivered=0,first=0;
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
    add(r," МиБ    CPU    ");
    number(r,list->online);
    add(r,"    CPL3    ");
    number(r,list->protectedCpus);
    add(line(view,1,AP_COLOR_DIM),"PID     Режим      Состояние   КиБ    Шаги       Программа");
    ApWord end=list->count>AP_VISIBLE?list->count-AP_VISIBLE:0;
    if (first>end) first=end;
    view->lines=list->count;
    view->first=first;
    for (ApWord i=0;i+first<list->count && i<AP_VISIBLE;++i) {
      const ApProcess *p=&list->tasks[first+i];
      r=line(view,2+i,p->state==3?AP_COLOR_ALERT:AP_COLOR_TEXT);
      number(r,p->pid);
      pad(r,8); add(r,p->native?"CPL3 C":"CPL3 A1");
      pad(r,19); add(r,p->state==3?"FAULT":p->state==2?"PAUSED":p->state==1?"WAIT":"READY");
      pad(r,31); number(r,list->privatePages[first+i]*4);
      pad(r,38); number(r,p->steps); pad(r,49); add(r,p->name);
    }
    r=line(view,10,AP_COLOR_DIM);
    if (sender) {
      add(r,"IPC  PID ");
      number(r,sender);
      add(r,"    ");
      number(r,word);
      add(r,delivered?"    Echo OK":"    Echo failed");
    } else add(r,"IPC     Отправьте слово на мой PID для проверки связи");
    r=line(view,11,AP_COLOR_DIM);
    add(r,"Кванты на других ядрах    ");
    number(r,list->apQuanta);
    if (list->ioPercent<=100) {
      add(r,"    I/O    ");
      number(r,list->ioPercent);
      add(r,"%");
    } else add(r,"    Пробел   обновить");
    show(q,view);
    ApWord key=waitFor(q,50);
    if (key&AP_SCROLL) first=key&~AP_SCROLL;
    else if (key==AP_SCAN+71) first=0;
    else if (key==AP_SCAN+79) first=end;
    else if (key==AP_SCAN+72 && first) --first;
    else if (key==AP_SCAN+80) ++first;
    else if (key==AP_SCAN+73) first=first>AP_VISIBLE?first-AP_VISIBLE:0;
    else if (key==AP_SCAN+81) first+=AP_VISIBLE;
  }
}
