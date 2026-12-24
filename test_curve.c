#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "native/curve.h"
static void check(const char *text,double x,double expected) {
  Curve c;
  double y;
  assert(curveCompile(&c,text) && curveSample(&c,x,&y));
  assert(absolute(y-expected)<1e-10);
}
static unsigned int seed=58921;
static unsigned int pick(void) { seed=1664525u*seed+1013904223u; return seed>>16; }
int main(void) {
  check("x",3,3);
  check("3*x^2 - 4.5 / (2+1)",-3,25.5);
  check("-x^2",2,-4);
  check("(-x)^2",2,4);
  check("2*-x+4 / x / 2",2,-3);
  check("x^-3",2,.125);
  check("sqrt(abs(x))",-9,3);
  check("Cos(pi)+SIN(PI / 2)",0,0);
  check("-.25+2.",0,1.75);
  const char *bad[]={""," ","-",".","x/","1..3","pi()","(x","sqrt","tan(x)",
    "1 2","x..","xxx","cos (3)z","2^","2^--1","2^13","x^2^3","0.1.2",
    "123456789012345","x\n","1e38","((((((((((((((1))))))))))))))"};
  Curve c;
  double y;
  for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
    assert(!curveCompile(&c,bad[i]) && !curveSample(&c,1,&y));
  }
  assert(curveCompile(&c,"1/x") && !curveSample(&c,0,&y));
  assert(curveCompile(&c,"sqrt(x)") && !curveSample(&c,-2,&y));
  assert(curveCompile(&c,"sin(x)^2 + cos(x)^2"));
  for (int i=-10000;i<=10000;i++) {
    assert(curveSample(&c,i*.5,&y) && absolute(1-y)<1e-10);
  }
  char text[64],alphabet[]="1234x()9^+-*/.sincoasqrt ";
  for (int i=0;i<100000;i++) {
    int len=pick()%63;
    for (int j=0;j<len;j++) text[j]=alphabet[pick()%(sizeof alphabet-1)];
    text[len]=0;
    if (curveCompile(&c,text) && curveSample(&c,(int)pick()-32768,&y)) assert(isfinite(y));
  }
  puts("PASS graph expressions, precedence, bounds, domains, 20001 identities and 100000 inputs");
}
