#include "app.h"
#include "editor_core.h"
typedef struct {
  Editor editor;
  ApDocumentView page;
  ApDocument file;
  ApWord find,confirm,termBytes;
  EdByte term[ED_INPUT+1];
  const char *status;
} TextState;
_Static_assert(sizeof(TextState)<=65536,"private editor state");

static int update(ApCall *q,TextState *s,int save) {
  Editor *e=&s->editor;
  ApWord result=call(q,save?AP_DOC_SAVE:AP_DOC_LOAD,0,s->file.revision,save?e->now.bytes:0);
  if (result!=AP_OK || q->bytes!=sizeof(ApDocument)) {
    s->status=result==AP_STALE?"Конфликт версий. Копия через F4   saveas PID ФАЙЛ":
              result==AP_BUSY?"Подождите и повторите сохранение.":
              result==AP_DENIED?"Открыто только для чтения.":"Ошибка документа. Проверьте диск и формат.";
    return 0;
  }
  moveBytes(&s->file,q->data,sizeof s->file);
  if (s->file.version!=APT_VERSION || s->file.page!=APT_PAGE || s->file.bytes>=AP_FILE_LIMIT) return 0;
  if (save) {
    e->saved=e->now.serial;
    s->status="Сохранено";
  } else {
    EdByte *memory=(EdByte *)(0xffff800000000000ULL+4096ULL*APT_PAGE);
    edBegin(e,memory,s->file.bytes,s->file.writable);
    s->status=e->writable?"Ctrl+A  выделить   Ctrl+C / X / V  внутри этого окна":"Только чтение";
  }
  return 1;
}

static void paint(ApCall *q,TextState *s) {
  Editor *e=&s->editor;
  ApDocumentView *page=&s->page;
  ApView *v=&page->view;
  zero(page,sizeof *page);
  ApMarks *m=&page->marks;
  ApRow *r=line(v,0,AP_COLOR_ACCENT);
  if (e->now.serial!=e->saved) add(r,"* ");
  add(r,s->file.name);
  v->first=e->first;
  v->lines=e->rows;
  m->caretRow=AP_VISIBLE;
  m->bytes=e->now.bytes;
  ApWord here=edVisualRow(e),start=edFirst(e,e->first);
  ApWord lo=edMin(e->now.position,e->now.anchor),hi=edMax(e->now.position,e->now.anchor);
  for (ApWord j=0;j<AP_VISIBLE && start<=e->now.bytes;j++) {
    ApWord end=edEnd(e,start);
    r=line(v,1+j,AP_COLOR_TEXT);
    ApWord used=0,col=0;
    for (ApWord pos=start;pos<end;) {
      ApWord width=edWidth(e->text[pos],col);
      col+=width;
      ApWord next=edRight(e,pos);
      if (e->text[pos]=='\t') {
        while (width--) r->text[used++]=' ';
      } else {
        moveBytes(r->text+used,e->text+pos,next-pos);
        used+=next-pos;
      }
      pos=next;
    }
    r->text[used]=0;
    if (e->first+j==here && !s->find) {
      m->caretRow=j;
      m->caretColumn=edColumn(e,start,e->now.position);
    }
    if (hi>start && lo<end) {
      m->selection[j].from=edColumn(e,start,edMax(start,lo));
      m->selection[j].to=edColumn(e,start,edMin(end,hi));
    }
    start=edNext(e,end);
  }
  r=line(v,9,AP_COLOR_ACCENT);
  if (s->find) {
    add(r,"Поиск   "); add(r,(char *)s->term); add(r,"_");
  } else {
    add(r,"Строка "); number(r,here+1); add(r," из "); number(r,e->rows);
    add(r,"    Столбец "); number(r,edColumn(e,edFirst(e,here),e->now.position)+1);
    add(r,"    Байт "); number(r,e->now.bytes);
  }
  add(line(v,10,AP_COLOR_DIM),s->status);
  add(line(v,11,AP_COLOR_DIM),s->find?
      "Enter  найти   Ctrl+F  закрыть поиск   Ctrl+G  дальше":
      "Ctrl+S  запись   Ctrl+F  поиск   Ctrl+Z / Y   Ctrl+R");
  moveBytes(q->data,page,sizeof *page);
  call(q,AP_DOC_PAINT,sizeof *page,s->file.revision,0);
}

static void change(TextState *s,ApWord result) {
  if (result==ED_NONE) return;
  s->status=result==ED_READONLY?"Только чтение":result==ED_FULL?"Достигнут предел размера документа":
            result==ED_EMPTY?"Нет выделения или нечего вставить":"";
}
static void search(TextState *s) {
  if (edFind(&s->editor,s->term,s->termBytes)) {
    s->status="Найдено. Ctrl+G для следующего совпадения";
    s->find=0;
  } else s->status="Совпадений нет";
}
static void command(ApCall *q,TextState *s,ApWord key) {
  Editor *e=&s->editor;
  int ctrl=!!(key&APT_CONTROL),shift=!!(key&APT_SHIFT);
  key&=~(APT_CONTROL|APT_SHIFT);
  ApWord code=key>=AP_SCAN?key-AP_SCAN:0;
  if (!(ctrl && code==19)) s->confirm=0;
  if (key&AP_SCROLL) {
    e->first=edMin(edBottom(e),key&~AP_SCROLL);
    return;
  }
  if (key&APT_POINT) {
    ApWord row=edMin(e->rows-1,e->first+((key>>8)&255));
    ApWord at=edIndex(e,row,key&255);
    if (key&APT_WORD) {
      if (at==e->now.bytes || edSpace(e->text[at])) at=edLeft(e,at);
      if (!edSpace(e->text[at])) {
        while (at && !edSpace(e->text[edLeft(e,at)])) at=edLeft(e,at);
        e->now.anchor=at;
        while (at<e->now.bytes && !edSpace(e->text[at])) at=edRight(e,at);
        shift=1;
      }
    }
    edCursor(e,at,shift);
    e->trail=at!=edFirst(e,row) && !(key&APT_WORD);
    edReveal(e);
    s->find=0;
    return;
  }
  if (ctrl && code==33) {
    s->find=!s->find;
    if (s->find) s->term[s->termBytes=0]=0;
    s->status="";
    return;
  }
  if (ctrl && code==34) { search(s);return; }
  if (s->find) {
    if (code==28) search(s);
    else if (code==14 && s->termBytes) {
      if ((s->term[--s->termBytes]&192)==128 && s->termBytes) --s->termBytes;
      s->term[s->termBytes]=0;
    } else if (key>=32 && key<AP_SCAN && s->termBytes+1+!!(key>>8)<=ED_INPUT) {
      s->term[s->termBytes++]=(EdByte)key;
      if (key>>8) s->term[s->termBytes++]=(EdByte)(key>>8);
      s->term[s->termBytes]=0;
    }
    return;
  }
  if (code==71 || code==72 || code==73 || code==75 || code==77 || code==79 || code==80 || code==81) {
    edNavigate(e,code,ctrl,shift);
    return;
  }
  if (code==14 || code==83) { change(s,edInsert(e,0,0,code==14?-1:1,ctrl));return; }
  if (ctrl) {
    if (code==31) {
      if (!e->writable) { s->status="Только чтение";return; }
      update(q,s,1);
    } else if (code==19) {
      if (e->now.serial!=e->saved && !s->confirm) {
        s->confirm=1;
        s->status="Повторите Ctrl+R для сброса изменений.";
      } else {
        update(q,s,0);
        s->confirm=0;
      }
    } else if (code==30) {
      e->now.anchor=0;
      edCursor(e,e->now.bytes,1);
    } else if (code==46 || code==45) {
      ApWord ok=edCopy(e);
      if (code==45 && ok==ED_OK) ok=edInsert(e,0,0,0,0);
      change(s,ok);
      if (ok==ED_OK && code==46) s->status="Скопировано в приватный буфер окна";
    } else if (code==47) change(s,e->clips?edInsert(e,e->clip,e->clips,0,0):ED_EMPTY);
    else if (code==44 || code==21) change(s,edUndo(e,code==21));
    return;
  }
  if (code==28) {
    const char *separator=e->ending==2?"\r\n":e->ending==1?"\r":"\n";
    change(s,edInsert(e,(const EdByte *)separator,1+(e->ending==2),0,0));
  } else if (code==15) change(s,edInsert(e,(const EdByte *)"\t",1,0,0));
  else if (key>=32 && key<AP_SCAN) {
    EdByte glyph[2]={(EdByte)key,(EdByte)(key>>8)};
    change(s,edInsert(e,glyph,1+!!glyph[1],0,0));
  }
}
__attribute__((section(".entry")))
void start(ApCall *q,TextState *s) {
  if (!update(q,s,0)) {
    add(line(&s->page.view,2,AP_COLOR_ALERT),"Документ недоступен. Проверьте файл и память.");
    show(q,&s->page.view);
    for (;;) waitFor(q,0);
  }
  for (;;) {
    paint(q,s);
    command(q,s,waitFor(q,0));
  }
}
