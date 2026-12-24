#include "calc_view.h"

typedef long long Fixed;
typedef unsigned long long Magnitude;
#define UNIT 1000000LL
#define DECIMAL_LIMIT 999999999999999LL
typedef struct {
  Fixed value,left;
  int places,replace,negative;
  CalcFrame display;
} Decimal;

static Magnitude magnitude(Fixed v) {
  return v<0?(Magnitude)-v:(Magnitude)v;
}
// Round the exact unsigned 128-bit product once, then apply the sign.
// Check the high half before DIV to keep overflow a normal input error.
static int scaledProduct(Fixed a,Fixed b,Fixed d,Fixed *out) {
  Magnitude divisor=magnitude(d);
  if (!divisor) return 0;
  unsigned __int128 full=(unsigned __int128)magnitude(a)*magnitude(b)+divisor/2;
  Magnitude high=full>>64,low=(Magnitude)full;
  if (high>=divisor) return 0;
  Magnitude result,rem;
  asm("divq %4":"=a"(result),"=d"(rem):"a"(low),"d"(high),"r"(divisor):"cc");
  if (result>DECIMAL_LIMIT) return 0;
  *out=((a<0)^(b<0)^(d<0)) ? -(Fixed)result:(Fixed)result;
  return 1;
}
static char *displayNumber(char *s,Fixed v,int digits,int negativeZero) {
  if (v<0 || (v==0 && negativeZero)) *s++='-';
  Magnitude u=magnitude(v);
  unsigned int whole=u/UNIT,fraction=u%UNIT;
  char reverse[10];
  int i=0;
  do { reverse[i++]='0'+whole%10; } while ((whole/=10));
  while (i) *s++=reverse[--i];
  if (digits<0) {
    digits=6;
    for (unsigned int f=fraction;digits && !(f%10);f/=10) --digits;
    if (!digits) { *s=0; return s; }
  }
  *s++='.';
  for (unsigned int d=100000;digits--;d/=10) *s++='0'+fraction/d%10;
  *s=0;
  return s;
}
static void decimalClear(Decimal *state) {
  unsigned char *data=(unsigned char *)state;
  for (unsigned int i=0;i<sizeof *state;++i) data[i]=0;
  state->places=-1;
}
static void decimalKey(Decimal *s,char c) {
  CalcFrame *v=&s->display;
  if (c=='c'||c=='C') { decimalClear(s); return; }
  if (v->error) {
    if (c<'0'||c>'9') return;
    decimalClear(s);
  }
  if (c==',') c='.';
  if (c=='x'||c=='X') c='*';
  if ((c>='0' && c<='9') || c=='.') {
    if (s->replace) {
      s->replace=s->negative=0;
      s->value=0;
      s->places=-1;
    }
    if (c=='.') { if (s->places<0) s->places=0; return; }
    int digit=(s->negative?-1:1)*(c-'0');
    if (s->places<0) {
      if (magnitude(s->value)<100000000ULL*UNIT) s->value=s->value*10+digit*UNIT;
    } else if (s->places<6) {
      int scale=100000;
      for (int j=0;j<s->places;++j) scale/=10;
      ++s->places;
      s->value+=digit*scale;
    }
    return;
  }
  if (c=='<') {
    if (s->replace) return;
    if (s->places<0) s->value=s->value/(10*UNIT)*UNIT;
    else if (s->places-->0) {
      int scale=UNIT;
      for (int i=0;i<s->places;++i) scale/=10;
      s->value=s->value/scale*scale;
    }
    return;
  }
  if (c=='~') {
    if (s->replace && v->op[0]) { s->value=0; s->places=-1; s->replace=0; }
    s->negative=!s->negative;
    s->value=-s->value;
    return;
  }
  char op=v->op[0];
  if (c=='%') {
    Fixed basis=(op=='+' || op=='-')?s->left:UNIT;
    if (!scaledProduct(s->value,basis,100*UNIT,&s->value)) { v->error=2; return; }
    s->negative=s->value<0;
    s->places=-1;
    s->replace=!op;
    return;
  }
  if (c!='+' && c!='-' && c!='*' && c!='/' && c!='=') return;
  if (op && s->replace && c!='=') { v->op[0]=c; return; }
  if (op) {
    if (op=='/' && !s->value) { v->error=1; return; }
    Fixed result=0;
    int valid=1;
    if (op=='+') result=s->left+s->value;
    else if (op=='-') result=s->left-s->value;
    else if (op=='*') valid=scaledProduct(s->left,s->value,UNIT,&result);
    else valid=scaledProduct(s->left,UNIT,s->value,&result);
    if (!valid || magnitude(result)>DECIMAL_LIMIT) { v->error=2; return; }
    for (int i=4;i;i--) {
      for (int j=0;j<48;++j) v->tape[i][j]=v->tape[i-1][j];
      for (int j=0;j<24;++j) v->answers[i][j]=v->answers[i-1][j];
    }
    char *t=displayNumber(v->tape[0],s->left,-1,0);
    *t++=' '; *t++=op; *t++=' ';
    displayNumber(t,s->value,-1,0);
    s->value=result;
    displayNumber(v->answers[0],result,-1,0);
  }
  s->negative=s->value<0;
  s->left=s->value;
  v->op[0]=c=='='?0:c;
  s->replace=1;
  s->places=-1;
}
static void decimalStep(Decimal *s,CalcFrame *frame) {
  decimalKey(s,(char)frame->command);
  displayNumber(s->display.value,s->value,s->places,s->negative);
  displayNumber(s->display.left,s->left,-1,0);
  s->display.ready=CALC_READY;
  for (unsigned int i=0;i<sizeof *frame;++i)
    ((unsigned char *)frame)[i]=((unsigned char *)&s->display)[i];
}
