#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native/editor_core.h"

static Editor e;
static EdByte memory[APT_MAP*4096];
static ApWord seed=1324;
static ApWord randomWord(void) {
  seed=seed*1664525u+1013904223u;
  return seed>>8;
}

static void checkState(void) {
  assert(e.text==memory && e.now.bytes<AP_FILE_LIMIT && !e.text[e.now.bytes]);
  assert(e.now.position<=e.now.bytes && (e.text[e.now.position]&192)!=128);
  assert(e.now.anchor<=e.now.bytes && (e.text[e.now.anchor]&192)!=128);
  assert(e.first<=edBottom(&e) && e.rows>=1 && e.rows<=AP_FILE_LIMIT);
  ApWord at=0,row=0,col=0;
  while (at<e.now.bytes) {
    if (e.text[at]=='\n' || e.text[at]=='\r') {
      ++row;
      col=0;
      if (e.text[at++]=='\r' && e.text[at]=='\n') ++at;
      continue;
    }
    ApWord next=e.text[at]=='\t'?(col+4)&~3u:col+1;
    if (next>APT_COLS) {
      ++row;
      col=0;
      next=e.text[at]=='\t'?4:1;
    }
    EdByte c=e.text[at++];
    if (c>=128) {
      assert(c==208 || c==209);
      assert(at<e.now.bytes && (e.text[at]&192)==128);
      ++at;
    } else assert(c=='\t' || (c>=32 && c<127));
    col=next;
  }
  assert(row+1==e.rows);
  assert(!e.now.position || e.text[e.now.position-1]!='\r' || e.text[e.now.position]!='\n');
  assert(e.applied<=e.depth && e.depth<=ED_HISTORY && e.used<=ED_STORE);
  ApWord current=edVisualRow(&e);
  assert(current<e.rows);
  ApWord start=edFirst(&e,current);
  ApWord column=edColumn(&e,start,e.now.position);
  assert(column<=APT_COLS && edIndex(&e,current,column)==e.now.position);
}
static void directed(void) {
  strcpy((char *)memory,"hello\tworld\r\nfoo\r\n");
  edBegin(&e,memory,strlen((char *)memory),1);
  assert(e.ending==2 && e.rows==3 && edIndex(&e,0,8)==6);
  assert(edLeft(&e,13)==11 && edRight(&e,11)==13);
  edNavigate(&e,79,0,0);
  assert(e.now.position==11);
  assert(edInsert(&e,NULL,0,1,0)==ED_OK);
  assert(!strcmp((char *)memory,"hello\tworldfoo\r\n"));
  assert(edUndo(&e,0)==ED_OK);
  assert(!strcmp((char *)memory,"hello\tworld\r\nfoo\r\n"));
  checkState();
  memset(memory,'a',200);
  memory[200]=0;
  edBegin(&e,memory,200,1);
  edNavigate(&e,79,0,0);
  assert(e.now.position==APT_COLS && !edVisualRow(&e));
  edNavigate(&e,80,0,0);
  assert(e.now.position==2*APT_COLS && edVisualRow(&e)==1);
  edNavigate(&e,71,0,0);
  assert(e.now.position==APT_COLS && edVisualRow(&e)==1);
  checkState();
  edBegin(&e,memory,200,1);
  for (int i=0;i<500;i++) assert(edInsert(&e,(const EdByte *)"z",1,0,0)==ED_OK);
  for (int i=0;i<ED_HISTORY;i++) assert(edUndo(&e,0)==ED_OK);
  assert(edUndo(&e,0)==ED_EMPTY && e.now.bytes==700-ED_HISTORY);
  for (int i=0;i<ED_HISTORY;i++) assert(edUndo(&e,1)==ED_OK);
  assert(edUndo(&e,1)==ED_EMPTY && e.now.bytes==700);
  assert(edUndo(&e,0)==ED_OK);
  assert(edInsert(&e,(const EdByte *)"012",3,0,0)==ED_OK);
  assert(e.now.bytes==702 && edUndo(&e,1)==ED_EMPTY);
  checkState();
  strcpy((char *)memory,"abc Привет\nДва ёж\nТри ЁЖ!");
  edBegin(&e,memory,strlen((char *)memory),1);
  assert(e.rows==3 && edFind(&e,(const EdByte *)"Ёж",4));
  assert(e.now.position-e.now.anchor==4 && edCopy(&e)==ED_OK && e.clips==4);
  assert(!memcmp(e.clip,"ёж",4));
  assert(edFind(&e,(const EdByte *)"ёж",4));
  assert(!memcmp(e.text+e.now.anchor,"ЁЖ",4));
  assert(edInsert(&e,e.clip,e.clips,0,0)==ED_OK);
  assert(!strcmp((char *)e.text,"abc Привет\nДва ёж\nТри ёж!"));
  assert(edUndo(&e,0)==ED_OK && edUndo(&e,0)==ED_EMPTY);
  assert(!strcmp((char *)e.text,"abc Привет\nДва ёж\nТри ЁЖ!"));
  assert(edUndo(&e,1)==ED_OK);
  edNavigate(&e,71,1,0);
  edNavigate(&e,77,1,1);
  assert(e.now.anchor==0 && e.now.position==4);
  assert(edInsert(&e,NULL,0,0,0)==ED_OK);
  assert(!strcmp((char *)e.text,"Привет\nДва ёж\nТри ёж!"));
  edNavigate(&e,79,0,0);
  assert(e.now.position==12);
  edNavigate(&e,80,0,0);
  assert(edColumn(&e,edFirst(&e,1),e.now.position)==6);
  e.writable=0;
  assert(edInsert(&e,NULL,0,-1,0)==ED_READONLY);
  checkState();
  memset(memory,'\n',AP_FILE_LIMIT-1);
  memory[AP_FILE_LIMIT-1]=0;
  edBegin(&e,memory,AP_FILE_LIMIT-1,1);
  assert(e.rows==AP_FILE_LIMIT);
  assert(edInsert(&e,(const EdByte *)"x",1,0,0)==ED_FULL);
  edNavigate(&e,79,1,0);
  assert(e.first==AP_FILE_LIMIT-AP_VISIBLE && e.now.position==AP_FILE_LIMIT-1);
  checkState();
  memset(memory,'a',AP_FILE_LIMIT-1);
  edBegin(&e,memory,AP_FILE_LIMIT-1,1);
  edNavigate(&e,79,1,1);
  assert(edCopy(&e)==ED_OK && e.clips==AP_FILE_LIMIT-1);
  assert(edInsert(&e,NULL,0,0,0)==ED_OK && !e.now.bytes);
  assert(edInsert(&e,e.clip,e.clips,0,0)==ED_OK && e.now.bytes==AP_FILE_LIMIT-1);
  checkState();
  for (int i=0;i<5;i++) {
    edNavigate(&e,71,1,1);
    e.clip[0]='A'+i;
    assert(edInsert(&e,e.clip,e.clips,0,0)==ED_OK && e.text[0]=='A'+i);
    assert(e.depth==1 && e.used==ED_STORE-2);
    assert(edUndo(&e,0)==ED_OK && e.text[0]==(i?'A'+i-1:'a'));
    assert(edUndo(&e,1)==ED_OK && e.text[0]=='A'+i);
    checkState();
  }
}
int main(void) {
  directed();
  static const ApWord keys[]={71,72,73,75,77,79,80,81};
  static const char *glyphs[]={"A","я","Ё"," ","\n","xyz","Слова","\r\n","\t","\r"};
  for (int j=0;j<100;j++) {
    for (int k=0;k<200;k++) memory[k]=randomWord()%15?'x':'\n';
    memory[200]=0;
    edBegin(&e,memory,200,1);
    for (int i=0;i<500;i++) {
      ApWord k=randomWord()%18;
      if (k<8) edNavigate(&e,keys[k],randomWord()%2,randomWord()%2);
      else if (k<12) {
        const char *g=glyphs[randomWord()%(sizeof glyphs/sizeof glyphs[0])];
        edInsert(&e,(const EdByte *)g,strlen(g),0,0);
      } else if (k==12) edUndo(&e,randomWord()%2);
      else if (k==13) edCopy(&e);
      else if (k==14 && e.clips && e.now.bytes<1024) edInsert(&e,e.clip,e.clips,0,0);
      else if (k==15) edFind(&e,(const EdByte *)"я",2);
      else edInsert(&e,NULL,0,(k&1)?-1:1,randomWord()%2);
      checkState();
    }
  }
  puts("PASS editor UTF-8, wrapping, find, selection, 50000 edits, copy and 131072 visual lines");
}
