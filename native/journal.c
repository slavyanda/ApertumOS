#include "app.h"

// The same read-only pager backs the viewer and the journal. Only the
// journal is given append permission, and only for its own file.
enum { CHECKPOINT=32, COLUMNS=55 };
typedef struct {
  ApView screen;
  ApWord checkpoint[AP_FILE_LIMIT/CHECKPOINT+1];
  ApWord length, rows, first, fd, chars, used, writable;
  char entry[2*COLUMNS+1];
} State;
_Static_assert(sizeof(State)<=65536, "private user memory");

static ApWord nextRow(const unsigned char *text,ApWord size,ApWord offset,ApRow *out) {
  ApWord j=0;
  for (ApWord col=0;offset<size && col<COLUMNS && text[offset]!='\n';++col) {
    unsigned char c=text[offset++];
    if (c>=128 && offset<size) {
      if (out) out->text[j++]=c;
      c=text[offset++];
    }
    if (out) out->text[j++]=c;
  }
  if (out) out->text[j]=0;
  if (offset<size && text[offset]=='\n') ++offset;
  return offset;
}

static ApWord endOf(State *s) {
  return s->rows>AP_VISIBLE?s->rows-AP_VISIBLE:0;
}
static ApWord refresh(ApCall *q,State *s,const unsigned char *text) {
  if (call(q,AP_READ,0,s->fd,0)!=AP_OK) return 0;
  s->length=q->arg[0];
  s->rows=0;
  for (ApWord i=0;i<s->length;) {
    if (!(s->rows%CHECKPOINT)) s->checkpoint[s->rows/CHECKPOINT]=i;
    i=nextRow(text,s->length,i,(ApRow *)0);
    ++s->rows;
  }
  return 1;
}

__attribute__((section(".entry")))
void start(ApCall *q,State *s,const unsigned char *text) {
  if (call(q,AP_DESCRIBE,0,0,0)!=AP_OK) return;
  s->writable=((ApIdentity *)q->data)->caps & AP_RIGHT_APPEND;
  ApWord opened=call(q,AP_OPEN,0,0,0)==AP_OK;
  s->fd=q->arg[0];
  ApWord ok=opened && refresh(q,s,text);
  if (s->writable) s->first=endOf(s);
  const char *status="";
  for (;;) {
    ApView *v=&s->screen;
    zero(v,sizeof *v);
    ApRow *r=line(v,0,AP_COLOR_ACCENT);
    add(r,s->writable?"Личный журнал   /   journal.txt":"Просмотр документа");
    add(r,"    ");
    number(r,s->rows);
    add(r," строк");
    if (ok) {
      v->lines=s->rows;
      v->first=s->first;
      ApWord offset=s->checkpoint[s->first/CHECKPOINT];
      for (ApWord j=0;j<s->first%CHECKPOINT;++j)
        offset=nextRow(text,s->length,offset,(ApRow *)0);
      for (ApWord j=0;j<AP_VISIBLE && offset<s->length;++j)
        offset=nextRow(text,s->length,offset,line(v,1+j,AP_COLOR_TEXT));
      if (!s->length)
        add(line(v,1,AP_COLOR_DIM),s->writable?"Введите первую запись и нажмите Enter.":"Пустой документ");
      if (s->writable) {
        r=line(v,9,AP_COLOR_ACCENT);
        add(r,"> "); add(r,s->entry); add(r,"_");
      }
      add(line(v,10,AP_COLOR_DIM),status);
      add(line(v,11,AP_COLOR_DIM),s->writable ?
          "Enter  добавить     PgUp / PgDn  листать     Esc  выход":
          "Home / End     PgUp / PgDn     Enter  обновить     Esc");
    } else {
      add(line(v,2,AP_COLOR_ALERT),"Документ недоступен. Откройте его заново.");
    }
    show(q,v);
    ApWord key=waitFor(q,0);
    if (!ok) continue;
    if (key&AP_SCROLL) s->first=key&~AP_SCROLL;
    else if (key==AP_SCAN+71) s->first=0;
    else if (key==AP_SCAN+79) s->first=endOf(s);
    else if (key==AP_SCAN+72 && s->first) --s->first;
    else if (key==AP_SCAN+80) ++s->first;
    else if (key==AP_SCAN+73) s->first=s->first>AP_VISIBLE?s->first-AP_VISIBLE:0;
    else if (key==AP_SCAN+81) s->first+=AP_VISIBLE;
    else if (key==AP_SCAN+28) {
      if (s->writable && s->chars) {
        moveBytes(q->data,s->entry,s->used);
        ApWord result=call(q,AP_APPEND,s->used,s->fd,0);
        if (result!=AP_OK) {
          status=result==AP_FULL?"Журнал заполнен. Сохраните запись в другом файле.":
                                "Запись не сохранена. Проверьте файл и диск.";
          continue;
        }
        status="Запись сохранена";
        s->entry[0]=0;
        s->used=s->chars=0;
      }
      ok=refresh(q,s,text);
      if (s->writable) s->first=endOf(s);
    } else if (s->writable && key==AP_SCAN+14 && s->used) {
      if (((unsigned char)s->entry[--s->used]&192)==128 && s->used) --s->used;
      --s->chars;
      s->entry[s->used]=0;
      status="";
    } else if (s->writable && key>=32 && key<AP_SCAN) {
      if (s->chars==COLUMNS) { status="Для продолжения добавьте запись."; continue; }
      s->entry[s->used++]=(char)key;
      if (key>>8) s->entry[s->used++]=(char)(key>>8);
      s->entry[s->used]=0;
      ++s->chars;
      status="";
    }
    if (s->first>endOf(s)) s->first=endOf(s);
  }
}
