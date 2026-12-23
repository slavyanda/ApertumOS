// Run the same word deletion and held-key logic as the native event loop,
// advancing the 100 Hz clock explicitly. No real keyboard or timer required.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned long long L;
#define APERTUM_VM
#define APERTUM_INSTALLER
enum { NOTE, TERM, FILES, BROWSER };
static int focus, lock, dialog, popup, menu, choice, ssdStage;
static int queryPos, pos, cursor, waiting, file, changed[1], form, namePos;
static char files[1][128], query[64], line[64], typed[64];
static struct { char url[64]; int cursor; } browser;
static L ticks;
static int front(void) { return focus; }
static int step(char *s, int i) { return i+1+((B)s[i]>=192); }
#include "word_delete.h"

int main(void) {
  focus=NOTE;
  strcpy(files[0],"один два, три");
  pos=strlen("один ");
  assert(deleteInFocus() && changed[0] && !strcmp(files[0],"один , три"));
  assert(deleteInFocus() && !strcmp(files[0],"один три"));
  assert(deleteInFocus() && !strcmp(files[0],"один "));
  assert(!deleteInFocus());

  focus=FILES;
  strcpy(typed,"name.txt");
  assert(!deleteInFocus() && !strcmp(typed,"name.txt"));
  form=2;
  assert(deleteInFocus() && !strcmp(typed,".txt"));
  focus=BROWSER;
  strcpy(browser.url,"http://old.example");
  browser.cursor=7;
  assert(deleteInFocus() && !strcmp(browser.url,"http://.example"));
  menu=1;
  choice=2;
  strcpy(query,"файл пример");
  assert(deleteInFocus() && !strcmp(query,"пример") && !choice);
  menu=0;

  focus=TERM;
  strcpy(line,"a b c d e f g h i j k l m n o p q r s t u v w x y z");
  waiting=1;
  assert(!deleteInFocus());
  waiting=0;
  startDeleting();
  startDeleting(); // repeated make codes must not bypass the initial delay
  assert(line[0]=='b' && deleting && deleteNext==42);
  ticks=41;
  assert(!repeatDelete() && line[0]=='b');
  ticks=42;
  assert(repeatDelete() && line[0]=='c' && deleteNext==58);
  for (ticks=58;ticks<106;ticks+=16) assert(repeatDelete());
  assert(repeatDelete() && deleteNext==115);
  for (ticks=115;ticks<187;ticks+=9) assert(repeatDelete());
  assert(repeatDelete() && deleteNext==192);
  focus=NOTE;
  ticks=192;
  pos=0;
  assert(!repeatDelete() && !deleting && !strcmp(files[0],"один "));
  lock=1;
  assert(!deleteInFocus());
  lock=0;
  ssdStage=1;
  assert(!deleteInFocus());
  puts("PASS Cyrillic, punctuation, editable fields, 420/160/90/50 ms and focus changes");
}
