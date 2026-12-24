// Cursor positions are UTF-8 byte offsets. A plain Delete erases one glyph.
// Ctrl+Delete advances by a word or punctuation group and trailing spaces.
static int wordClass(B c) {
  if (c<=32) return 0;
  if (c>=128 || (c>='0' && c<='9') || (c>='A' && c<='Z') ||
      (c>='a' && c<='z') || c=='_') return 1;
  return 2;
}

enum { DELETE_GLYPH, DELETE_WORD, DELETE_RIGHT, DELETE_LEFT };
static int deleteText(char *s, int *cursorAt, int *mode) {
  int at=*cursorAt, end=at;
  // At the end of a draft, remove the preceding word. Choose the direction
  // once so a hold beginning in the middle never crosses into the prefix.
  if (*mode==DELETE_WORD) *mode=s[at] ? DELETE_RIGHT : DELETE_LEFT;
  if (*mode==DELETE_LEFT) {
    if (!at) return 0;
    while (at && (s[at-1]==' ' || s[at-1]=='\t')) at--;
    if (at) {
      int kind=wordClass(s[at-1]);
      do at=back(s,at); while (at && kind && wordClass(s[at-1])==kind);
      if (kind) while (at && (s[at-1]==' ' || s[at-1]=='\t')) at--;
    }
    *cursorAt=at;
  } else {
    if (!s[at]) return 0;
    int kind=wordClass(s[at]);
    end=step(s,end);
    if (*mode==DELETE_RIGHT) {
      if (kind) while (s[end] && wordClass(s[end])==kind) end=step(s,end);
      while (s[end]==' ' || s[end]=='\t') end++;
    }
  }
  while ((s[at++]=s[end++])!=0) {}
  return 1;
}

// -1 leaves plain Delete to non-text UI actions. A 0 is an editable field
// with nothing to erase. Neither case may start an automatic repeat.
static int deleteInFocus(int *mode) {
  if (lock || dialog || popup) return -1;
#ifdef APERTUM_INSTALLER
  if (ssdStage) return -1;
#endif
  if (menu) {
    choice=0;
    return deleteText(query,&queryPos,mode);
  }
  int a=front();
  if (a==NOTE) {
    if (note.picking) return 0;
    if (!deleteText(files[file],&pos,mode)) return 0;
    note.manual=0;
    changed[file]=1;
    return 1;
  }
  if (a==TERM && !waiting) {
    scrollRows=0;
    return deleteText(line,&cursor,mode);
  }
  if (a==FILES && (form==1 || form==2)) {
    notice="";
    return deleteText(typed,&namePos,mode);
  }
#ifdef APERTUM_VM
  if (a==BROWSER) return deleteText(browser.url,&browser.cursor,mode);
#endif
  return -1;
}

// USB HID provides edges only. Native has 10 ms PIT ticks, PC Preview
// advances a software clock in its firmware event loop.
static L deleteClock(void) {
#ifdef APERTUM_VM
  return ticks;
#else
  return runtimeClock;
#endif
}
static int deleting, deleteWindow, deleteMenu, deleteMode;
static L deleteStart, deleteNext;
static int startDeleting(int words) {
  deleteMode=words ? DELETE_WORD : DELETE_GLYPH;
  int result=deleteInFocus(&deleteMode);
  deleting=result>0;
  deleteWindow=front();
  deleteMenu=menu;
  deleteStart=deleteClock();
  deleteNext=deleteStart+42;
  return result>=0 || words;
}
static int repeatDelete(void) {
  L now=deleteClock();
  if (!deleting || now<deleteNext) return 0;
  L age=now-deleteStart;
  deleteNext=now+(age<105 ? 16 : age<180 ? 9 : 5);
  if (deleteWindow!=front() || menu!=deleteMenu || deleteInFocus(&deleteMode)<=0) {
    deleting=0;
    return 0;
  }
  return 1;
}
