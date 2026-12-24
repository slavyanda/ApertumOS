#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native/decimal.h"

static void evaluate(const char *keys,const char *result,unsigned error) {
  Decimal d;
  decimalClear(&d);
  CalcFrame v={0};
  while (*keys) {
    v.command=*keys++;
    decimalStep(&d,&v);
    assert(calcValid(&v));
  }
  assert(v.error==error);
  if (!error) assert(!strcmp(v.value,result));
}

static unsigned long long randomValue(void) {
  static unsigned long long x=26771;
  x=x*6364136223846793005ULL+1442695040888963407ULL;
  return x;
}
int main(void) {
  evaluate("123+456=","579",0);
  evaluate("2/3=","0.666667",0);
  evaluate("1/2000000=","0.000001",0);
  evaluate("~1/2000000=","-0.000001",0);
  evaluate("1-3=","-2",0);
  evaluate("3,01*100=","301",0);
  evaluate("0.1+0.2=","0.3",0);
  evaluate("25+20%=","30",0);
  evaluate("200-15%=","170",0);
  evaluate("2~*7=","-14",0);
  evaluate("999999999.999999*1=","999999999.999999",0);
  evaluate("999999999.999999+0.000001=","",2);
  evaluate("999999999.999999/0.000001=","",2);
  evaluate("25/0=","",1);
  evaluate("25/0=7*2=","14",0);
  evaluate("5.001<","5.00",0);
  evaluate("c~0.000000","-0.000000",0);
  evaluate("1+2=+3=+4=+5=+6=+7=","28",0);
  for (int i=0;i<200000;++i) {
    Fixed a=(Fixed)(randomValue()%1999999999999999ULL)-DECIMAL_LIMIT;
    Fixed b=(Fixed)(randomValue()%1999999999999999ULL)-DECIMAL_LIMIT;
    Fixed d=(Fixed)(randomValue()%1999999999999999ULL)-DECIMAL_LIMIT;
    if (i%2) b%=10000000;
    if (i%3) d=UNIT;
    if (!d) d=1;
    Fixed out=0;
    int success=scaledProduct(a,b,d,&out);
    __int128 full=(__int128)a*b;
    __int128 expected=full/d;
    Fixed rem=full%d;
    if (magnitude(rem)*2>=magnitude(d)) expected+=((full<0)^(d<0))?-1:1;
    assert(success==(expected<=DECIMAL_LIMIT && expected>=-DECIMAL_LIMIT));
    if (success) assert(out==expected);
  }
  CalcFrame v={.ready=CALC_READY};
  assert(calcValid(&v));
  v.error=5;
  assert(!calcValid(&v));
  v.error=0;
  memset(v.answers[4],'9',sizeof v.answers[4]);
  assert(!calcValid(&v));
  puts("PASS decimal input, rounding, 200000 signed products, bounds and reply validation");
}
