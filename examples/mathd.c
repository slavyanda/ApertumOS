// Signed headless ASU1 service. Expressions are bounded by the same
// compiler used by the graph application. The reply is plain ASCII.
#include "unit.h"
#include "curve.h"
static ApWord evaluate(ApService *s) {
  char formula[CURVE_MAX+1];
  if (!s->bytes || s->bytes>CURVE_MAX) return 0;
  for (ApWord j=0;j<s->bytes;j++) {
    unsigned char c=s->data[j];
    if (c<32 || c>126 || c=='x' || c=='X') return 0;
    formula[j]=c;
  }
  formula[s->bytes]=0;
  Curve f;
  double value;
  if (!curveCompile(&f,formula) || !curveSample(&f,0,&value)) return 0;
  // The evaluator bounds values by 10^12. Scale by 10^6 and strip
  // trailing zeros, keeping the conversion in the signed 64-bit range.
  long long units=(long long)(absolute(value)*1000000+.5);
  ApWord at=0,used=0;
  if (value<0 && units) s->data[at++]='-';
  unsigned char digits[24];
  do { digits[used++]='0'+units%10; } while ((units/=10) || used<7);
  while (used>6) s->data[at++]=digits[--used];
  ApWord zeroes=0;
  while (zeroes<6 && digits[zeroes]=='0') ++zeroes;
  if (zeroes<6) {
    s->data[at++]='.';
    while (used>zeroes) s->data[at++]=digits[--used];
  }
  return at;
}
__attribute__((section(".entry")))
void start(ApService *s) {
  serve(s,ASU_SUCCESS,0);
  for (;;) {
    ApWord n=evaluate(s);
    serve(s,n?ASU_SUCCESS:ASU_INVALID,n);
  }
}
