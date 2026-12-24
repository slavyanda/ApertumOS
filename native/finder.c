// The search window has one narrowly scoped grant. It cannot enumerate
// raw files, choose an inode, read the index or communicate with a peer.
#include "app.h"
#include "search_api.h"

typedef struct {
  ApView view;
  ApSearchPage page;
  ApWord selected,first,used,editing,error;
  unsigned char term[APD_TERM+1];
} Finder;

static void startQuery(ApCall *q,Finder *f) {
  if (!f->used) return;
  moveBytes(q->data,f->term,f->used);
  f->error=call(q,AP_FIND,f->used,0,0);
  f->selected=f->first=0;
  f->editing=0;
  zero(&f->page,sizeof f->page);
}
static void page(ApCall *q,Finder *f) {
  ApWord status=call(q,AP_RESULTS,0,f->first,0);
  if (status!=AP_OK || q->bytes!=sizeof f->page) {
    f->error=status?status:AP_BAD;
    return;
  }
  moveBytes(&f->page,q->data,sizeof f->page);
  f->first=f->page.first;
}
static void paint(ApCall *q,Finder *f) {
  ApView *v=&f->view;
  ApSearchPage *p=&f->page;
  zero(v,sizeof *v);
  ApRow *r=line(v,0,AP_COLOR_ACCENT);
  add(r,"> "); add(r,(const char *)f->term);
  if (f->editing) add(r,"_");
  if (f->error) {
    add(line(v,1,AP_COLOR_ALERT),f->error==AP_STALE?"Список изменился. Повторите поиск.":
        f->error==AP_FULL?"Недостаточно памяти.":"Служба поиска недоступна.");
  } else if (f->editing) {
    add(line(v,1,AP_COLOR_DIM),"Введите имя или часть текста и нажмите Enter");
  } else {
    r=line(v,1,AP_COLOR_DIM);
    add(r,p->state==APD_PENDING?"Идёт поиск    ":"Найдено    ");
    number(r,p->count);
    add(r,"    Проверено    "); number(r,p->scanned); add(r," из "); number(r,p->total);
    for (ApWord i=0;i<AP_VISIBLE && i+p->first<p->count;i++) {
      ApMatch *entry=p->row+i;
      ApWord selected=i+p->first==f->selected;
      r=line(v,i+2,selected?AP_COLOR_ACCENT:AP_COLOR_TEXT);
      add(r,selected?"> ":"  ");
      add(r,entry->match==APD_TEXT?"Текст    ":"Имя      ");
      add(r,entry->name);
    }
    v->lines=p->count;
    v->first=p->first;
  }
  add(line(v,10,AP_COLOR_DIM),"Enter   открыть    Стрелки   выбор    F7   изменить");
  add(line(v,11,AP_COLOR_DIM),"Поиск в личных текстовых файлах без учёта регистра");
  show(q,v);
}
__attribute__((section(".entry")))
void start(ApCall *q,Finder *f,const unsigned char *initial) {
  f->editing=1;
  while (f->used<APD_TERM && initial[f->used]) {
    f->term[f->used]=initial[f->used];
    f->used++;
  }
  if (f->used) startQuery(q,f);
  for (;;) {
    if (!f->editing && !f->error) page(q,f);
    paint(q,f);
    ApWord key=waitFor(q,(!f->error && !f->editing && f->page.state==APD_PENDING)?8:0);
    if (!key) continue;
    if (key==AP_SCAN+28) {
      if (f->editing || f->error || !f->page.count) startQuery(q,f);
      else f->error=call(q,AP_OPEN_RESULT,0,f->selected,0);
      continue;
    }
    if (key==AP_SCAN+65) { f->editing=1; f->error=0; continue; }
    if (key==AP_SCAN+14) {
      f->editing=1;
      f->error=0;
      if (f->used) {
        do f->used--; while (f->used && (f->term[f->used]&192)==128);
        f->term[f->used]=0;
      }
      continue;
    }
    if (key>=32 && key<AP_SCAN) {
      if (!f->editing) f->used=0;
      f->error=0;
      f->editing=1;
      if (f->used+1+(key>255)<=APD_TERM) {
        f->term[f->used++]=(unsigned char)key;
        if (key>255) f->term[f->used++]=key>>8;
        f->term[f->used]=0;
      }
      continue;
    }
    if (f->editing || !f->page.count || f->error) continue;
    if (key&AP_SCROLL) f->selected=f->first=key&~AP_SCROLL;
    else if (key&AP_CLICK) {
      ApWord index=f->first+(key&~AP_CLICK);
      if (index<f->page.count) {
        if (index==f->selected) f->error=call(q,AP_OPEN_RESULT,0,index,0);
        f->selected=index;
      }
    } else if (key==AP_SCAN+71) f->selected=0;
    else if (key==AP_SCAN+79) f->selected=f->page.count-1;
    else if (key==AP_SCAN+72 && f->selected) --f->selected;
    else if (key==AP_SCAN+80) ++f->selected;
    else if (key==AP_SCAN+73)
      f->selected=f->selected>AP_VISIBLE?f->selected-AP_VISIBLE:0;
    else if (key==AP_SCAN+81) f->selected+=AP_VISIBLE;
    if (f->selected>=f->page.count) f->selected=f->page.count-1;
    if (f->selected<f->first) f->first=f->selected;
    if (f->selected>=f->first+AP_VISIBLE) f->first=f->selected-AP_VISIBLE+1;
  }
}
