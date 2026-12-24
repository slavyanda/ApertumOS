// Visual rows use the same UTF-8 glyph boundaries as editing. A newline or
// a full-width final line leaves a blank row for a caret at end of file.
typedef struct { int count, row, column; } NoteLayout;
static NoteLayout noteLayout(char *s,int caret,int cols) {
  NoteLayout layout={1,0,0};
  int col=0;
  for (int p=0;s[p];p=step(s,p)) {
    if (s[p]=='\n' || ++col==cols) {
      layout.count++;
      col=0;
    }
    if (p<caret) {
      layout.row=layout.count-1;
      layout.column=col;
    }
  }
  return layout;
}

static int noteOffset(char *s,int cols,int target,int column) {
  int row=0,col=0,p=0;
  while (s[p]) {
    if (row==target && (col>=column || s[p]=='\n' || col==cols-1)) break;
    if (s[p]=='\n' || ++col==cols) {
      row++;
      col=0;
    }
    p=step(s,p);
  }
  return p;
}

static int noteFirst(NoteLayout layout,int first,int visible,int follow) {
  if (follow) first=clamp(first,layout.row-visible+1,layout.row);
  return clamp(first,0,max(0,layout.count-visible));
}
