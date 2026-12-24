#include "app.h"
#include "channel_text.h"
typedef struct {
  ApView view;
  ApRow history[64];
  ApWord token,peer,first,size,glyphs,bytes;
  char entry[APC_LINE_BYTES+1];
} Talk;
_Static_assert(sizeof(Talk)<65536,"talk memory");
static void post(Talk *t,int own,const char *s) {
  if (t->size==64) {
    for (ApWord i=1;i<64;i++) moveBytes(t->history+i-1,t->history+i,sizeof(ApRow));
    --t->size;
  }
  ApRow *row=t->history+t->size++;
  row->color=own?AP_COLOR_ACCENT:AP_COLOR_TEXT;
  row->text[0]=0;
  add(row,own?"Я    ":"Вход ");
  add(row,s);
  t->first=t->size>AP_VISIBLE?t->size-AP_VISIBLE:0;
}
__attribute__((section(".entry")))
void start(ApCall *q,Talk *t) {
  const char *status="";
  for (;;) {
    ApWord connected=call(q,AP_CHANNEL_INFO,0,0,0)==AP_OK;
    ApWord token=connected?q->arg[0]:0;
    if (t->token!=token) {
      zero(t,sizeof *t);
      t->token=token;
      t->peer=connected?q->arg[1]:0;
      status=connected?"Канал открыт":"Канал закрыт";
    }
    ApWord count=connected?q->arg[2]:0;
    while (count--) {
      if (call(q,AP_CHANNEL_READ,0,token,0)!=AP_OK) break;
      if (!packetLine(q->data,q->bytes)) {
        status="Отклонены неверные данные";
        continue;
      }
      q->data[q->bytes]=0;
      post(t,0,(const char *)q->data);
    }
    ApView *v=&t->view;
    zero(v,sizeof *v);
    ApRow *r=line(v,0,AP_COLOR_ACCENT);
    if (connected) {
      add(r,"APM1    Собеседник PID ");
      number(r,t->peer);
      for (ApWord i=0;i<AP_VISIBLE && t->first+i<t->size;i++)
        moveBytes(v->row+i+1,t->history+t->first+i,sizeof(ApRow));
      v->first=t->first;
      v->lines=t->size;
      r=line(v,9,AP_COLOR_ACCENT);
      add(r,"> "); add(r,t->entry); add(r,"_");
    } else {
      add(r,"APM1    Ожидание соединения");
      add(line(v,2,AP_COLOR_TEXT),"Откройте ещё один канал командой talk");
      add(line(v,3,AP_COLOR_TEXT),"или запустите программу с разрешением на обмен.");
      add(line(v,5,AP_COLOR_TEXT),"В терминале F4 введите link PID1 PID2");
      add(line(v,6,AP_COLOR_DIM),"У каждого окна свой PID над разделителем.");
    }
    add(line(v,10,AP_COLOR_DIM),status);
    add(line(v,11,AP_COLOR_DIM),connected?
        "Enter   отправить    PgUp / PgDn   история    Esc   выход":
        "Соединение подтверждает владелец рабочего стола.");
    show(q,v);
    ApWord key=waitFor(q,0);
    if (!connected || key==AP_CHANNEL_EVENT) continue;
    ApWord end=t->size>AP_VISIBLE?t->size-AP_VISIBLE:0;
    if (key==AP_SCAN+71) t->first=0;
    else if (key==AP_SCAN+79) t->first=end;
    else if (key==AP_SCAN+73) t->first=t->first>AP_VISIBLE?t->first-AP_VISIBLE:0;
    else if (key==AP_SCAN+81) t->first+=AP_VISIBLE;
    else if (key&AP_SCROLL) t->first=key&~AP_SCROLL;
    else if (key==AP_SCAN+28 && t->bytes) {
      moveBytes(q->data,t->entry,t->bytes);
      ApWord result=call(q,AP_CHANNEL_SEND,t->bytes,token,0);
      if (result==AP_OK) {
        post(t,1,t->entry);
        t->entry[0]=t->bytes=t->glyphs=0;
        status="Передано в очередь";
      } else status=result==AP_FULL?"Очередь заполнена. Повторите отправку.":"Канал закрыт";
      continue;
    } else if (key==AP_SCAN+14 && t->bytes) {
      if (((unsigned char)t->entry[--t->bytes]&192)==128 && t->bytes) --t->bytes;
      t->entry[t->bytes]=0;
      --t->glyphs;
    } else if (key>=32 && key<AP_SCAN && t->glyphs<APC_LINE_GLYPHS) {
      t->entry[t->bytes++]=(char)key;
      if (key>>8) t->entry[t->bytes++]=(char)(key>>8);
      t->entry[t->bytes]=0;
      ++t->glyphs;
    }
    if (t->first>end) t->first=end;
  }
}
