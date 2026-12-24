#include "app.h"
#include "unit.h"
typedef struct {
  ApView view;
  ApWord token,len,busy,revision;
  char input[49],reply[32];
} Desk;
static int numeric(const ApCall *q) {
  if (!q->bytes || q->bytes>=32) return 0;
  for (ApWord j=0;j<q->bytes;j++)
    if ((q->data[j]<'0' || q->data[j]>'9') && q->data[j]!='.' && q->data[j]!='-') return 0;
  return 1;
}
__attribute__((section(".entry")))
void start(ApCall *q,Desk *d) {
  for (;;) {
    ApWord ok=call(q,AP_UNIT_INFO,0,0,0)==AP_OK;
    ApWord token=ok?q->arg[0]:0;
    if (token!=d->token) {
      zero(d,sizeof *d);
      d->token=token;
      d->revision=q->arg[2];
    }
    if (token && q->arg[3] && call(q,AP_UNIT_TAKE,0,token,0)==AP_OK) {
      if (q->arg[1]!=ASU_SUCCESS || !numeric(q)) d->busy=2;
      else {
        moveBytes(d->reply,q->data,q->bytes);
        d->reply[q->bytes]=0;
        d->busy=0;
      }
    }
    ApView *v=&d->view;
    zero(v,sizeof *v);
    add(line(v,0,AP_COLOR_ACCENT),"Вычисления   /   ASU1");
    if (token) {
      ApRow *r=line(v,2,AP_COLOR_DIM);
      add(r,"Служба подключена   /   версия "); number(r,d->revision);
      r=line(v,4,AP_COLOR_TEXT);
      add(r,"> "); add(r,d->input); add(r,"_");
      if (d->busy==2) add(line(v,6,AP_COLOR_ALERT),"Проверьте выражение");
      else if (d->busy) add(line(v,6,AP_COLOR_DIM),"Ожидание ответа");
      else if (d->reply[0]) {
        r=line(v,6,AP_COLOR_ACCENT);
        add(r,"= "); add(r,d->reply);
      }
      add(line(v,9,AP_COLOR_DIM),"Например   sqrt(81) + 2^6   или   sin(0.5)");
      add(line(v,11,AP_COLOR_DIM),"Enter   вычислить     Del   очистить");
    } else {
      add(line(v,2,AP_COLOR_ALERT),"Нет подключения");
      add(line(v,4,AP_COLOR_TEXT),"Откройте терминал клавишей F4.");
      add(line(v,6,AP_COLOR_TEXT),"unit bind mathd PID");
      add(line(v,8,AP_COLOR_DIM),"PID указан в верхней части окна.");
    }
    show(q,v);
    ApWord key=waitFor(q,0);
    if (!token || key==AP_UNIT_EVENT || d->busy==1) continue;
    if (key==AP_SCAN+28 && d->len) {
      moveBytes(q->data,d->input,d->len);
      d->busy=call(q,AP_UNIT_ASK,d->len,token,0)==AP_OK?1:2;
      continue;
    }
    if (key==AP_SCAN+83) d->len=0;
    else if (key==AP_SCAN+14 && d->len) --d->len;
    else if (key>=32 && key<127 && d->len<48) d->input[d->len++]=key;
    else continue;
    d->input[d->len]=0;
    d->busy=d->reply[0]=0;
  }
}
