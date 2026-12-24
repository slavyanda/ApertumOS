// Documents live in the file cache. Each editor owns just its cursor and
// picker, so two editors of the same document never overwrite a private copy.
typedef struct {
  int picking, folder, row, first;
  int top, manual;
} NotePicker;
typedef struct {
  int file, pos;
  NotePicker note;
} NoteView;
static NotePicker note;

static void noteRecycled(int root) {
  // Invalidate inactive windows too, before purge can reuse the inode.
  if (under(file, root)) {
    file = pos = 0;
    note = (NotePicker){0};
  } else if (note.picking && under(note.folder, root))
    note = (NotePicker){0};
  for (int id = APP_END; id < windowCount; id++) {
    if (!win[id].active || win[id].app != NOTE) continue;
    NoteView *v = win[id].view;
    if (under(v->file, root))
      *v = (NoteView){0};
    else if (v->note.picking && under(v->note.folder, root))
      v->note = (NotePicker){0};
  }
}

// Another editor or a shell command can shorten the shared text or
// replace an ASCII byte at this position with the middle of a UTF-8 glyph.
static void noteClampCursor(void) {
  pos = min(pos, length(files[file]));
  while (pos && ((B)files[file][pos] & 192) == 128) pos--;
}
