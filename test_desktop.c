// Feed make/break codes to the desktop's real modifier and deletion logic.
// Advance the 100 Hz clock explicitly. No real keyboard or timer required.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned long long L;
#define APERTUM_VM
#define APERTUM_INSTALLER
enum { NOTE, TERM, FILES, BROWSER };
static int focus, lock, dialog, popup, menu, choice, ssdStage, ru, scrollRows;
static int queryPos, pos, cursor, waiting, file, changed[1], form, namePos;
static char files[1][128], query[64], line[64], typed[64], *notice;
static struct { char url[64]; int cursor; } browser;
static struct { int picking, manual; } note;
static L ticks;
static int front(void) { return focus; }
static int step(char *s, int i) { return i+1+((B)s[i]>=192); }
static int back(char *s, int i) { return i-1-((B)s[i-1]>=128); }
static void toggleMenu(void) { menu^=1; }
#include "word_delete.h"
#include "keyboard.h"

static void modifiers(void) {
  assert(keyCharacter(30,0)=='a' && keyCharacter(2,0)=='1');
  keyPress(42);
  keyPress(54);
  keyPress(170);
  assert(keyCharacter(30,0)=='A' && keyCharacter(2,0)=='!');
  keyPress(182);
  keyPress(58);
  keyPress(58); // holding Caps Lock must not toggle twice
  keyPress(186);
  assert(keyCharacter(30,0)=='A' && keyCharacter(2,0)=='1');
  assert(keyCharacter(41,0)==96 && keyCharacter(41,1)=='~');
  assert(keyCharacter(39,1)==':' && keyCharacter(51,1)=='<');
  keyPress(42);
  assert(keyCharacter(30,0)=='a' && keyCharacter(2,0)=='!');
  assert(keyCharacter(41,1)==96 && keyCharacter(39,1)==';');
  keyPress(56); // Shift, then Alt
  keyPress(56);
  assert(!ru);
  keyPress(170);
  assert(ru);
  keyPress(184);
  keyPress(100); // right Alt, then right Shift
  keyPress(54);
  assert(ru);
  keyPress(228);
  keyPress(182);
  assert(!ru);
  keyPress(56); keyPress(42);
  assert(keyPress(15));
  keyPress(143); keyPress(170); keyPress(184);
  assert(!ru);
  keyPress(58);
  keyPress(186);
  assert(!keyboard.caps);
  keyPress(91);
  assert(!menu);
  keyPress(219);
  assert(menu);
  keyPress(92);
  keyPress(220);
  assert(!menu);
  keyPress(91);
  assert(keyPress(32) && keyboard.super);
  keyPress(160);
  keyPress(219);
  assert(!menu && !keyboard.super);
  lock=1;
  keyPress(91);
  keyPress(219);
  keyPress(56);
  keyPress(42);
  keyPress(184);
  keyPress(170);
  assert(!menu && !ru);
  lock=0;
}

static void fields(void) {
  int mode=DELETE_WORD;
  focus=NOTE;
  strcpy(files[0],"один два, три");
  pos=strlen("один ");
  assert(deleteInFocus(&mode)>0 && changed[0] && !strcmp(files[0],"один , три"));
  assert(deleteInFocus(&mode)>0 && !strcmp(files[0],"один три"));
  assert(deleteInFocus(&mode)>0 && !strcmp(files[0],"один "));
  assert(!deleteInFocus(&mode)); // never reverse direction during a hold
  note.picking=1;
  assert(startDeleting(1) && !deleting && !strcmp(files[0],"один "));
  note.picking=0;

  focus=FILES;
  strcpy(typed,"name.txt");
  assert(!startDeleting(0) && !deleting);
  assert(startDeleting(1) && !deleting && !strcmp(typed,"name.txt"));
  form=2;
  assert(deleteInFocus(&mode)>0 && !strcmp(typed,".txt"));
  focus=BROWSER;
  strcpy(browser.url,"http://old.example");
  browser.cursor=7;
  assert(deleteInFocus(&mode)>0 && !strcmp(browser.url,"http://.example"));
  menu=1;
  choice=2;
  strcpy(query,"файл пример");
  assert(deleteInFocus(&mode)>0 && !strcmp(query,"пример") && !choice);
  menu=0;

  focus=TERM;
  waiting=1;
  assert(deleteInFocus(&mode)<0);
  waiting=0;
  lock=1;
  assert(deleteInFocus(&mode)<0);
  lock=0;
  ssdStage=1;
  assert(deleteInFocus(&mode)<0);
  ssdStage=0;
  strcpy(line,"один два");
  cursor=strlen(line);
  mode=DELETE_WORD;
  assert(deleteInFocus(&mode)>0 && !strcmp(line,"один") && cursor==(int)strlen(line));
  assert(deleteInFocus(&mode)>0 && !*line && !cursor);
  assert(!deleteInFocus(&mode));
}

static void repeats(void) {
  focus=TERM;
  strcpy(line,"a b c d e f g h i j k l m n o p q r s t u v w x y z");
  keyPress(29);
  assert(keyPress(83) && startDeleting(keyboard.ctrl));
  assert(!keyPress(83)); // PS/2 typematic must respect the initial delay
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
  assert(!keyPress(83));
  keyPress(211);
  keyPress(157);
  assert(keyPress(83) && startDeleting(keyboard.ctrl));
  assert(!strcmp(files[0],"дин "));
  ticks+=42;
  assert(repeatDelete() && !strcmp(files[0],"ин "));
  keyPress(211);
  ticks+=42;
  assert(!repeatDelete() && !strcmp(files[0],"ин "));
  keyPress(97);
  assert(keyPress(83) && startDeleting(keyboard.ctrl) && deleting);
  keyPress(225); // release right Ctrl first, keep Delete held
  assert(!deleting && !keyPress(83));
  keyPress(211);
}

int main(void) {
  modifiers();
  fields();
  repeats();
  puts("PASS Caps Lock, Shift, Alt+Shift, Win, UTF-8 glyph and word deletion, end fallback and repeat");
}
