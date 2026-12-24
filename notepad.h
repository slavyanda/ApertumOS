#include "note_layout.h"
// The picker has no effect on the directory or range selected in Files.
enum { NOTE_ROWS = 7, NOTE_ROW = 31 };
enum { NOTE_SAVE, NOTE_OPEN, NOTE_NEW, NOTE_WINDOW };

static int noteList(int *ids) {
  int n = 0;
  for (int i = 0; i < COUNT; i++)
    if (nodes[i].parent == (U)note.folder && !nodes[i].flags &&
        (nodes[i].type == TXT || (nodes[i].type == DIR && i != APPS)))
      ids[n++] = i;
  note.row = clamp(note.row, 0, max(0, n - 1));
  note.first=clamp(note.first,note.row-NOTE_ROWS+1,note.row);
  note.first=clamp(note.first,0,max(0,n-NOTE_ROWS));
  return n;
}
static void noteMove(int rows) {
  int ids[COUNT];
  note.row += rows;
  noteList(ids);
}
static void noteChoose(int i) {
  if (nodes[i].type == DIR) {
    note.folder = i;
    note.row = 0;
  } else
    openText(i);
}
static void noteUp(void) {
  if (note.folder != ROOT) {
    note.folder = nodes[note.folder].parent;
    note.row = 0;
  }
}
static void noteAction(int action) {
  if (action == NOTE_SAVE) {
    if (!syncVolume()) notify("Не удалось сохранить файл");
    else notify(liveMode ? "Сохранено в RAM до перезапуска" : "Файл сохранён на диск");
  } else if (action == NOTE_OPEN) {
    note.picking=1;
    note.folder=nodes[file].parent;
    note.first=note.row=0;
  } else if (action == NOTE_NEW) {
    int j = createNoteFile(nodes[file].parent);
    if (j >= 0) openText(j);
  } else if (action == NOTE_WINDOW)
    newWindow(NOTE);
}
static int noteCols(int w) { return (w-80)/9; }
static int noteRows(int h) { return 11+(h-420)/21; }

static NoteLayout measureNote(int w,int h) {
  NoteLayout layout=noteLayout(files[file],pos,noteCols(w));
  note.top=noteFirst(layout,note.top,noteRows(h),!note.manual);
  return layout;
}

static void noteKey(int k, char c, int ctrl, int shift) {
  if (ctrl) {
    if (k == 31) noteAction(NOTE_SAVE);
    if (k == 24) noteAction(NOTE_OPEN);
    if (k == 49) noteAction(shift ? NOTE_WINDOW : NOTE_NEW);
    if (k == 79 && !note.picking) { pos=length(files[file]); note.manual=0; }
    return;
  }
  if (note.picking) {
    if (k == 14) noteUp();
    if (k == 72 || k == 80) noteMove(k == 72 ? -1 : 1);
    if (k == 73 || k == 81) noteMove(k == 73 ? -NOTE_ROWS : NOTE_ROWS);
    if (k == 79) noteMove(COUNT);
    if (k == 28) {
      int ids[COUNT];
      if (noteList(ids)) noteChoose(ids[note.row]);
    }
    return;
  }
  if (k==72 || k==80 || k==73 || k==81) {
    int w=win[NOTE].full ? W : win[NOTE].w;
    int h=win[NOTE].full ? workHeight : win[NOTE].h;
    NoteLayout layout=measureNote(w,h);
    int delta=(k==72 || k==80) ? 1 : noteRows(h)-1;
    if (k==72 || k==73) delta=-delta;
    int row=clamp(layout.row+delta,0,layout.count-1);
    pos=noteOffset(files[file],noteCols(w),row,layout.column);
    if (k==73 || k==81) note.top+=delta;
    note.manual=0;
    return;
  }
  if (c || k == 14 || k == 28 || k == 83) changed[file] = 1;
  if (c || k==14 || k==28 || k==75 || k==77 || k==79 || k==83) note.manual=0;
  edit(files[file], &pos, CAP, k, k == 28 ? '\n' : c, ru);
}

static void notePicker(int x, int y, int w, int h, int click) {
  int ids[COUNT], n = noteList(ids);
  int first = note.first;
  if (click) {
    if (note.folder != ROOT && hit(x, y, 92, 34)) { noteUp(); return; }
    if (first && hit(x+340, y, 52, 34)) { noteMove(-NOTE_ROWS); return; }
    if (first + NOTE_ROWS < n && hit(x+398, y, 52, 34)) { noteMove(NOTE_ROWS); return; }
    if (hit(x+458, y, 118, 34)) { note.picking=0; return; }
  } else {
    if (note.folder != ROOT) button(x, y, 92, "Вверх", 0);
    txt(x+102, y+8, mint, note.folder == ROOT ? "Главная" : clipName(nodes[note.folder].name, 24));
    if (first) button(x+340, y, 52, " <", 0);
    if (first + NOTE_ROWS < n) button(x+398, y, 52, " >", 0);
    button(x+458, y, 118, "Отмена", 0);
    if (!n) txt(x, y+55, muted, "Нет папок и текстовых файлов");
    txt(x, y+h-142, muted, "Enter  Открыть   Backspace  Вверх   PgUp/PgDn   Esc  Отмена");
  }
  for (int row = first; row < min(n, first + NOTE_ROWS); row++) {
    int v = y + 40 + (row - first) * NOTE_ROW, i = ids[row];
    int over = hit(x, v, w-56, NOTE_ROW-1);
    if (click) {
      if (over) { noteChoose(i); return; }
    } else {
      int selected = row == note.row;
      card(x, v, w-56, NOTE_ROW-1, selected ? mint : over ? light : ink);
      txt(x+12, v+6, selected ? ink : muted, nodes[i].type == DIR ? "Папка" : "Текст");
      txt(x+94, v+6, selected ? ink : white, clipName(nodes[i].name, (w-162)/9));
    }
  }
}

static void noteEditor(int x,int y,int w,int h,int click) {
  char *s=files[file];
  int cols=noteCols(w),rows=noteRows(h);
  NoteLayout layout=measureNote(w,h);
  if (click) {
    if (!hit(x,y,cols*9+9,rows*21)) return;
    pos=noteOffset(s,cols,note.top+(my-y)/21,(mx-x+4)/9);
    note.manual=0;
    return;
  }
  int row=0,col=0;
  for (int p=noteOffset(s,cols,note.top,0);s[p] && row<rows;) {
    int q=step(s,p);
    char ch[]={s[p],q-p==2 ? s[p+1] : 0,0};
    if (*ch!='\n') txt(x+col*9,y+row*21,white,ch);
    if (*ch=='\n' || ++col==cols) {
      row++;
      col=0;
    }
    p=q;
  }
  int cursorRow=layout.row-note.top;
  if (cursorRow>=0 && cursorRow<rows)
    box(x+layout.column*9,y+cursorRow*21,2,18,mint);
}
static void noteWindow(int x, int y, int w, int h, int click) {
  static const int offsets[] = {0, 128, 250, 404, 584};
  static char *labels[] = {"Сохранить", "Открыть", "Новый файл", "Новое окно"};
  for (int i = 0; i < 4; i++) {
    int u = x + offsets[i], width = offsets[i+1] - offsets[i] - 8;
    if (click) {
      if (hit(u, y, width, 34)) { noteAction(i); return; }
    } else button(u, y, width, labels[i], i == (note.picking ? NOTE_OPEN : NOTE_SAVE));
  }
  if (note.picking) { notePicker(x, y+40, w, h, click); return; }
  if (!click) {
    txt(x, y+47, mint, clipName(nodes[file].name, (w-220)/9));
    txt(x+w-196, y+47, muted, ru ? "Alt+Shift   RU" : "Alt+Shift   EN");
    txt(txt(x, y+h-102, muted, num(length(files[file]))), y+h-102, muted,
        !mounted || ioError ? " / 131071 байт    Ошибка записи"
        : changed[file] ? " / 131071 байт    Изменено"
        : liveMode ? " / 131071 байт    В RAM до перезапуска"
                   : " / 131071 байт    Сохранено на диск");
  }
  noteEditor(x,y+78,w,h,click);
}
