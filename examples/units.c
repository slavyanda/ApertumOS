// A standalone APX1 program. All input is local to this window. Integer
// arithmetic keeps byte counts exact, even on CPUs without user FP support.
#include "app.h"
typedef unsigned long long Wide;
static void decimal(ApRow *row,Wide v) {
  char text[21];
  ApWord at=20;
  text[at]=0;
  do { text[--at]='0'+v%10; } while ((v/=10));
  add(row,text+at);
}
static Wide scale(ApWord unit) {
  Wide v=1;
  for (ApWord i=0;i<unit;i++) v*=1024;
  return v;
}
static const char *label(ApWord unit) {
  return unit==0?"B":unit==1?"KiB":unit==2?"MiB":"GiB";
}
static void fraction(ApRow *row,Wide v,Wide factor) {
  decimal(row,v/factor);
  ApWord n=(v%factor)*1000/factor;
  char tail[]={'.','0'+n/100,'0'+n/10%10,'0'+n%10,0};
  add(row,tail);
}
__attribute__((section(".entry")))
void start(ApCall *q,ApView *v) {
  ApWord unit=2,input=0,limit=0;
  for (;;) {
    zero(v,sizeof *v);
    add(line(v,0,AP_COLOR_ACCENT),"Размер данных");
    ApRow *r=line(v,2,AP_COLOR_TEXT);
    add(r,"> "); number(r,input); add(r," "); add(r,label(unit));
    Wide bytes=scale(unit)*input;
    add(line(v,4,AP_COLOR_DIM),"Двоичные единицы          Десятичные единицы");
    Wide si=1;
    for (ApWord i=1;i<=3;i++) {
      si*=1000;
      r=line(v,4+i,AP_COLOR_TEXT);
      fraction(r,bytes,scale(i)); add(r," "); add(r,label(i));
      pad(r,26); fraction(r,bytes,si); add(r,i==1?" kB":i==2?" MB":" GB");
    }
    r=line(v,8,AP_COLOR_ACCENT);
    decimal(r,bytes); add(r," B");
    if (limit) add(line(v,9,AP_COLOR_ALERT),"Максимум 999999999");
    add(line(v,10,AP_COLOR_DIM),"Стрелки вверх и вниз   единицы    C   очистить");
    add(line(v,11,AP_COLOR_DIM),"0-9   ввод    Backspace   стереть    Q   выход");
    show(q,v);
    ApWord key=waitFor(q,0);
    limit=0;
    if (key>='0' && key<='9') {
      if (input<=99999999) input=input*10+(key-'0');
      else limit=1;
    } else if (key==AP_SCAN+14) input/=10;
    else if (key==AP_SCAN+72) unit=(unit+1)%4;
    else if (key==AP_SCAN+80) unit=(unit+3)%4;
    else if (key=='c'||key=='C') input=0;
    else if (key=='q'||key=='Q') return;
  }
}
