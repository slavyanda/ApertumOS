// UTF-8 positions in every editable field are byte offsets. Skip the word
// to the right and its separator, without stepping through a multibyte glyph.
static int wordClass(B c) {
  if (c<=32) return 0;
  if (c>=128 || (c>='0' && c<='9') || (c>='A' && c<='Z') ||
      (c>='a' && c<='z') || c=='_') return 1;
  return 2;
}
static int deleteForward(char *s,int at) {
  if (!s[at]) return 0;
  int end=at, kind=wordClass(s[at]);
  while (s[end] && wordClass(s[end])==kind) end=step(s,end);
  if (kind) while (s[end]==' ' || s[end]=='\t') end++;
  while ((s[at++]=s[end++])!=0) {}
  return 1;
}

static int deleteInFocus(void) {
  if (lock || dialog || popup) return 0;
#ifdef APERTUM_INSTALLER
  if (ssdStage) return 0;
#endif
  if (menu) {
    choice=0;
    return deleteForward(query,queryPos);
  }
  int a=front();
  if (a==NOTE) {
    if (!deleteForward(files[file],pos)) return 0;
    changed[file]=1;
    return 1;
  }
  if (a==TERM && !waiting) return deleteForward(line,cursor);
  if (a==FILES && (form==1 || form==2)) return deleteForward(typed,namePos);
#ifdef APERTUM_VM
  if (a==BROWSER) return deleteForward(browser.url,browser.cursor);
#endif
  return 0;
}

#ifdef APERTUM_VM
// PIT ticks are 10 ms. USB HID provides edges only. Ignore redundant PS/2
// make codes and cancel on either key-up or a change of focus.
static int deleting, deleteWindow, deleteMenu;
static L deleteStart, deleteNext;
static void startDeleting(void) {
  if (deleting) return;
  if (!deleteInFocus()) return;
  deleting=1;
  deleteWindow=front();
  deleteMenu=menu;
  deleteStart=ticks;
  deleteNext=deleteStart+42;
}
static int repeatDelete(void) {
  if (!deleting || ticks<deleteNext) return 0;
  L age=ticks-deleteStart;
  deleteNext=ticks+(age<105 ? 16 : age<180 ? 9 : 5);
  if (deleteWindow!=front() || menu!=deleteMenu || !deleteInFocus()) {
    deleting=0;
    return 0;
  }
  return 1;
}
#else
// The firmware preview delivers one complete stroke per repeat.
static void startDeleting(void) { deleteInFocus(); }
#endif
