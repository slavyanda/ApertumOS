// Memory diagnostics for a single process. Tests only its own anonymous
// pages. Nothing here addresses the kernel or another application.
#include "app.h"
#include "heap.h"
typedef struct {
  ApView view;
  ApMemory block;
  ApHeapInfo info;
  ApWord filled,sealed,active,done,pid;
  const char *status;
} Memory;
static void amount(ApView *v,ApWord n,const char *label,ApWord pages) {
  ApRow *r=line(v,n,AP_COLOR_TEXT);
  add(r,label);
  pad(r,20); number(r,pages*4); add(r," КиБ");
}
static void present(ApCall *q,Memory *m) {
  ApView *v=&m->view;
  zero(v,sizeof *v);
  add(line(v,0,AP_COLOR_ACCENT),"Проверка памяти    /    AHM1");
  amount(v,2,"Зарезервировано",m->info.reserved);
  amount(v,3,"В памяти",m->info.resident);
  amount(v,4,"Таблицы страниц",m->info.tables);
  amount(v,5,"Лимит процесса",m->info.limit);
  ApRow *r=line(v,6,AP_COLOR_DIM);
  add(r,"Страниц проверено   "); number(r,m->done);
  add(r,"    Обращений к ядру   "); number(r,m->info.faults);
  add(line(v,8,AP_COLOR_ACCENT),m->active?"Проверка страниц":m->status);
  add(line(v,9,AP_COLOR_DIM),"1   4 МиБ     2   16 МиБ     3   128 МиБ");
  add(line(v,10,AP_COLOR_DIM),"T   запись     V   чтение     S   только чтение");
  add(line(v,11,AP_COLOR_DIM),"Z   сбросить     F   освободить     Q   выход");
  show(q,v);
}
static void inspect(Memory *m) {
  volatile ApWord *p=heapPointer(m->block);
  ApWord limit=m->done+512;
  if (limit>m->block.pages) limit=m->block.pages;
  while (m->done<limit) {
    ApWord i=m->done,a=1024*i,b=a+1023;
    ApWord marker=m->pid*31337u+(i*2654435761u);
    if (p[a]!=(m->filled?marker:0) || p[b]!=(m->filled?~marker:0)) {
      m->status="Ошибка проверки данных";
      m->active=0;
      return;
    }
    if (m->active==1) { p[a]=marker;p[b]=~marker; }
    ++m->done;
  }
  if (m->done==m->block.pages) {
    if (m->active==1) m->filled=1;
    m->status=m->active==1?"Шаблон записан":m->filled?"Данные совпадают":"Страницы обнулены";
    m->active=0;
  }
}
__attribute__((section(".entry")))
void start(ApCall *q,Memory *m) {
  if (call(q,AP_DESCRIBE,0,0,0)!=AP_OK || q->bytes!=sizeof(ApIdentity)) return;
  ApIdentity who;
  moveBytes(&who,q->data,sizeof who);
  m->pid=who.pid;
  m->status="Выберите объём памяти";
  for (;;) {
    if (m->active) inspect(m);
    if (heapInfo(q,&m->info)!=AP_OK) return;
    present(q,m);
    if (m->active) { call(q,AP_YIELD,0,0,0);continue; }
    ApWord key=waitFor(q,0);
    if (key=='q') return;
    if (key>='1' && key<='3') {
      ApWord n=key=='1'?1024:key=='2'?4096:32768;
      if (m->block.token) m->status="Сначала освободите область";
      else m->status=heapReserve(q,&m->block,n)==AP_OK?"Область выделена":"Недостаточно памяти или превышен лимит";
    } else if (m->block.token) {
      if (key=='f' && heapFree(q,&m->block)==AP_OK) {
        m->filled=m->sealed=m->done=0;
        m->status="Память освобождена";
      } else if (key=='s' && heapSeal(q,m->block)==AP_OK) {
        m->sealed=1;
        m->status="Защита от записи включена";
      } else if (key=='z') {
        if (heapReset(q,m->block)==AP_OK) {
          m->filled=m->done=0;
          m->status="Данные сброшены";
        } else m->status="Сброс запрещён";
      } else if (key=='t' && m->sealed) m->status="Запись запрещена";
      else if (key=='t' || key=='v') {
        m->done=0;
        m->active=key=='t'?1:2;
      }
    }
  }
}
