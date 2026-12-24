#ifndef APERTUM_CURVE
#define APERTUM_CURVE
// Compile once to bounded postfix instructions. No allocation, libc or
// evaluation of machine code. A domain error leaves a gap in the curve.
enum { CURVE_MAX=48, C_X=1,C_VALUE,C_NEG,C_SIN,C_COS,C_SQRT,C_ABS,C_POW };
typedef struct { int op; double value; } CurveOp;
typedef struct { CurveOp op[64]; int count; } Curve;
typedef struct { Curve *curve; const char *s; int depth; } Parser;
static double absolute(double x) { return x>=0?x:-x; }
static double sine(double x) {
  const double pi=3.14159265358979323846;
  x-=(long long)(x/(2*pi)+(x<0?-.5:.5))*(2*pi);
  if (x>pi/2) x=pi-x;
  else if (x<-pi/2) x=-pi-x;
  double term=x,y=x;
  for (int i=2;i<=20;i+=2) { term*=-x*x/(i*(i+1)); y+=term; }
  return y;
}
static char peek(Parser *p) {
  while (*p->s==' ') ++p->s;
  return *p->s;
}
static int take(Parser *p,const char *name) {
  peek(p);
  const char *s=p->s;
  while (*name) {
    char c=*s++;
    if (c>='A' && c<='Z') c+=32;
    if (c!=*name++) return 0;
  }
  p->s=s;
  return 1;
}
static int emit(Parser *p,int op,double value) {
  Curve *c=p->curve;
  if (c->count>=64) return 0;
  c->op[c->count++]=(CurveOp){op,value};
  return 1;
}
static int expression(Parser *,int);
static int atom(Parser *p) {
  if (take(p,"x")) return emit(p,C_X,0);
  if (take(p,"pi")) return emit(p,C_VALUE,3.14159265358979323846);
  int op=take(p,"sin")?C_SIN:take(p,"cos")?C_COS:take(p,"sqrt")?C_SQRT:take(p,"abs")?C_ABS:0;
  if (take(p,"(")) {
    if (!expression(p,0) || !take(p,")")) return 0;
    return !op || emit(p,op,0);
  }
  if (op) return 0;
  int digits=0,fraction=0;
  double n=0,divisor=1;
  for (;;) {
    char c=*p->s;
    if (c=='.' && !fraction) fraction=1;
    else if (c>='0' && c<='9') {
      if (++digits>12) return 0;
      if (fraction) divisor*=10;
      n=n*10+(c-'0');
    } else break;
    ++p->s;
  }
  return digits && n/divisor<=1e8 && emit(p,C_VALUE,n/divisor);
}
static int expression(Parser *p,int level) {
  if (++p->depth>12) return 0;
  char sign=peek(p);
  if (sign=='-' || sign=='+') {
    ++p->s;
    if (!expression(p,2) || (sign=='-' && !emit(p,C_NEG,0))) return 0;
  } else {
    if (!atom(p)) return 0;
    if (take(p,"^")) {
      int negative=take(p,"-"),n=0;
      if (peek(p)<'0' || *p->s>'9') return 0;
      while (*p->s>='0' && *p->s<='9') {
        n=n*10+(*p->s++-'0');
        if (n>12) return 0;
      }
      if (!emit(p,C_POW,negative?-n:n)) return 0;
    }
  }
  for (;;) {
    char op=peek(p);
    int priority=(op=='+' || op=='-')?1:(op=='*' || op=='/')?2:0;
    if (priority<=level) break;
    ++p->s;
    if (!expression(p,priority) || !emit(p,op,0)) return 0;
  }
  --p->depth;
  return 1;
}
static int curveCompile(Curve *out,const char *s) {
  out->count=0;
  for (int i=0;s[i];i++) if (i>=CURVE_MAX || s[i]<32 || s[i]>126) return 0;
  Parser p={out,s,0};
  if (!expression(&p,0) || peek(&p)) { out->count=0; return 0; }
  return 1;
}
static int curveSample(const Curve *curve,double x,double *y) {
  int n=0;
  double stack[64];
  if (curve->count<1 || curve->count>64) return 0;
  for (int i=0;i<curve->count;i++) {
    CurveOp op=curve->op[i];
    double v;
    if (op.op==C_X || op.op==C_VALUE) v=op.op==C_X?x:op.value;
    else {
      if (n<1) return 0;
      v=stack[--n];
      if (op.op==C_NEG) v=-v;
      else if (op.op==C_ABS) v=absolute(v);
      else if (op.op==C_SQRT) {
        if (v<0) return 0;
        asm("sqrtsd %1,%0":"=x"(v):"x"(v));
      } else if (op.op==C_SIN || op.op==C_COS) {
        if (absolute(v)>1e8) return 0;
        v=sine(v+(op.op==C_COS?1.57079632679489661923:0));
      } else if (op.op==C_POW) {
        if (!(op.value>=-12 && op.value<=12)) return 0;
        int e=(int)op.value;
        if (e<0 && v==0) return 0;
        double factor=e<0?1/v:v;
        v=1;
        for (int k=e<0?-e:e;k>0;k--) v*=factor;
      } else {
        if (n<1) return 0;
        double a=stack[--n];
        if (op.op=='+') v=a+v;
        else if (op.op=='-') v=a-v;
        else if (op.op=='*') v=a*v;
        else if (op.op=='/' && v!=0) v=a/v;
        else return 0;
      }
    }
    if (!(v>=-1e12 && v<=1e12)) return 0;
    stack[n++]=v;
  }
  if (n!=1) return 0;
  *y=stack[0];
  return 1;
}
#endif
