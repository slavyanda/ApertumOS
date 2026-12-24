// A signed APX1 checklist. Access only a private AKV1 value, never a path.
// Two windows can update the same list. A stale revision must be reloaded
// before another save, and a draft survives the reload.
#include "app.h"
enum { FORMAT=0x314b5354, LIMIT=40, GLYPHS=45 };
typedef struct { ApWord done; char text[92]; } Item;
typedef struct { ApWord format,count; Item item[LIMIT]; } List;
typedef struct {
  ApView view;
  List list,next;
  ApWord revision,first,selection,confirm,error,used,glyphs,unavailable;
  char draft[92];
} Model;
_Static_assert(sizeof(List)<=AP_TEXT && sizeof(Model)<65536,"APC1 checklist limits");

static ApWord itemBytes(ApWord count) { return 8+count*sizeof(Item); }
static ApWord valid(const List *l,ApWord bytes) {
  if (bytes<8 || l->format!=FORMAT || l->count>LIMIT || itemBytes(l->count)!=bytes) return 0;
  for (ApWord i=0;i<l->count;i++) {
    const Item *r=l->item+i;
    if (r->done>1 || !r->text[0]) return 0;
    ApWord n=0,pos=0;
    while (pos<sizeof r->text && r->text[pos]) {
      ApWord c=(unsigned char)r->text[pos++];
      if (++n>GLYPHS || c<32) return 0;
      if (c<127) continue;
      if ((c!=208 && c!=209) || pos>=sizeof r->text) return 0;
      ApWord b=(unsigned char)r->text[pos++];
      if (c==208 ? !(b==129 || (b>=144 && b<=191)) :
                    !(b==145 || (b>=128 && b<=143))) return 0;
    }
  }
  return 1;
}
static void clampList(Model *m) {
  ApWord count=m->list.count;
  if (m->selection>=count) m->selection=count?count-1:0;
  if (m->first>m->selection) m->first=m->selection;
  if (m->first+AP_VISIBLE<=m->selection) m->first=m->selection-AP_VISIBLE+1;
  ApWord end=count>AP_VISIBLE?count-AP_VISIBLE:0;
  if (m->first>end) m->first=end;
}
static ApWord refresh(ApCall *q,Model *m) {
  m->confirm=0;
  m->unavailable=1;
  if (call(q,AP_STATE_LOAD,0,0,0)!=AP_OK ||
      (q->bytes && !valid((const List *)q->data,q->bytes))) return AP_IO;
  m->revision=q->arg[0];
  zero(&m->list,sizeof m->list);
  if (q->bytes) moveBytes(&m->list,q->data,q->bytes);
  m->list.format=FORMAT;
  clampList(m);
  m->unavailable=0;
  return AP_OK;
}
static ApWord save(ApCall *q,Model *m,ApWord selected) {
  ApWord bytes=itemBytes(m->next.count);
  moveBytes(q->data,&m->next,bytes);
  ApWord result=call(q,AP_STATE_SAVE,bytes,m->revision,0);
  if (result==AP_STALE) return refresh(q,m)==AP_OK?AP_STALE:AP_IO;
  if (result==AP_OK) {
    m->revision=q->arg[0];
    moveBytes(&m->list,&m->next,sizeof m->list);
    m->selection=selected;
    m->draft[0]=0;
    m->used=m->glyphs=0;
    clampList(m);
  }
  return result;
}
static void paint(ApCall *q,Model *m) {
  ApView *v=&m->view;
  zero(v,sizeof *v);
  ApRow *r=line(v,0,AP_COLOR_ACCENT);
  add(r,"> "); add(r,m->draft); add(r,"_");
  if (m->unavailable || m->error==AP_IO)
    add(line(v,1,AP_COLOR_ALERT),"Ошибка хранилища. F7   перечитать список");
  else if (m->error==AP_STALE)
    add(line(v,1,AP_COLOR_ALERT),"Список обновлён в другом окне. Проверьте и повторите.");
  else if (m->error==AP_FULL)
    add(line(v,1,AP_COLOR_ALERT),"Список или диск заполнен");
  else if (m->error)
    add(line(v,1,AP_COLOR_ALERT),"Запись отложена. Повторите действие.");
  else if (m->confirm)
    add(line(v,1,AP_COLOR_ALERT),"Нажмите Delete ещё раз для удаления");
  else {
    ApWord completed=0;
    for (ApWord i=0;i<m->list.count;i++) completed+=m->list.item[i].done;
    r=line(v,1,AP_COLOR_DIM);
    add(r,"Выполнено    "); number(r,completed); add(r," из "); number(r,m->list.count);
    add(r,"      Версия    "); number(r,m->revision);
  }
  for (ApWord i=0;i<AP_VISIBLE && m->first+i<m->list.count;i++) {
    ApWord selected=m->first+i==m->selection;
    Item *t=m->list.item+m->first+i;
    r=line(v,i+2,selected?AP_COLOR_ACCENT:t->done?AP_COLOR_DIM:AP_COLOR_TEXT);
    add(r,selected?"> ":"  "); add(r,t->done?"[x]  ":"[ ]  "); add(r,t->text);
  }
  if (!m->list.count) add(line(v,3,AP_COLOR_TEXT),"Напишите первую задачу и нажмите Enter");
  v->first=m->first;
  v->lines=m->list.count;
  add(line(v,10,AP_COLOR_DIM),"Enter   добавить или отметить    Стрелки   выбор");
  add(line(v,11,AP_COLOR_DIM),"Delete   удалить    F7   обновить    До 40 задач");
  show(q,v);
}
__attribute__((section(".entry")))
void start(ApCall *q,Model *m) {
  m->error=refresh(q,m);
  for (;;) {
    paint(q,m);
    ApWord key=waitFor(q,0);
    if (!key) continue;
    if (key==AP_SCAN+65) { m->error=refresh(q,m); continue; }
    if (m->unavailable) continue;
    ApWord confirm=m->confirm;
    m->confirm=m->error=0;
    if (key>=32 && key<AP_SCAN) {
      if (m->glyphs<GLYPHS && (key!=' ' || m->used)) {
        m->draft[m->used++]=(char)key;
        if (key>255) m->draft[m->used++]=key>>8;
        m->draft[m->used]=0;
        ++m->glyphs;
      }
    } else if (key==AP_SCAN+14 && m->used) {
      do --m->used; while (m->used && (m->draft[m->used]&192)==128);
      m->draft[m->used]=0;
      --m->glyphs;
    } else if (key==AP_SCAN+28 && m->used) {
      if (m->list.count==LIMIT) { m->error=AP_FULL; continue; }
      moveBytes(&m->next,&m->list,sizeof m->next);
      Item *t=&m->next.item[m->next.count++];
      zero(t,sizeof *t);
      moveBytes(t->text,m->draft,m->used+1);
      m->error=save(q,m,m->next.count-1);
    } else if (m->list.count) {
      if (key&AP_CLICK) {
        ApWord i=m->first+(key&~AP_CLICK);
        if (i>=m->list.count) continue;
        if (m->selection==i && !m->used) key=AP_SCAN+28;
        m->selection=i;
      }
      if (key==AP_SCAN+28 || (key==AP_SCAN+83 && !m->used)) {
        if (key==AP_SCAN+83 && !confirm) { m->confirm=1; continue; }
        moveBytes(&m->next,&m->list,sizeof m->next);
        if (key==AP_SCAN+28) m->next.item[m->selection].done^=1;
        else {
          --m->next.count;
          for (ApWord j=m->selection;j<m->next.count;j++)
            moveBytes(&m->next.item[j],&m->next.item[j+1],sizeof(Item));
          zero(&m->next.item[m->next.count],sizeof(Item));
        }
        m->error=save(q,m,m->selection);
      } else if (key&AP_SCROLL) m->selection=m->first=key&~AP_SCROLL;
      else if (key==AP_SCAN+71) m->selection=0;
      else if (key==AP_SCAN+79) m->selection=m->list.count-1;
      else if (key==AP_SCAN+72 && m->selection) --m->selection;
      else if (key==AP_SCAN+80) ++m->selection;
      else if (key==AP_SCAN+73)
        m->selection=m->selection>AP_VISIBLE?m->selection-AP_VISIBLE:0;
      else if (key==AP_SCAN+81) m->selection+=AP_VISIBLE;
      clampList(m);
    }
  }
}
