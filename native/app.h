#include "api.h"

// Arguments use the process's own 4 KiB exchange page. int 81h preserves
// all integer registers and returns with the kernel's reply in that page.
static inline ApWord call(ApCall *q, ApWord op, ApWord size, ApWord a, ApWord b) {
  q->version=AP_VERSION;
  q->op=op;
  q->result=0;
  q->bytes=size;
  q->arg[0]=a;
  q->arg[1]=b;
  q->arg[2]=q->arg[3]=0;
  asm volatile("int $0x81" ::: "memory","cc");
  return q->result;
}
static inline void zero(void *data,ApWord length) {
  unsigned char *p=data;
  for (ApWord i=0;i<length;++i) p[i]=0;
}
static inline void moveBytes(void *dst,const void *src,ApWord length) {
  unsigned char *to=dst;
  const unsigned char *from=src;
  for (ApWord i=0;i<length;++i) to[i]=from[i];
}
static inline ApRow *line(ApView *v, ApWord i, ApWord color) {
  ApRow *r=&v->row[i];
  r->color=color;
  r->text[0]=0;
  return r;
}
static inline ApWord sizeOf(const char *s) {
  ApWord n=0;
  while (s[n]) ++n;
  return n;
}
static inline void add(ApRow *r,const char *s) {
  ApWord n=sizeOf(r->text);
  while (*s) {
    ApWord bytes=((unsigned char)*s>=128)?2:1;
    if (n+bytes>=AP_LINE) break;
    r->text[n++]=*s++;
    if (bytes==2 && *s) r->text[n++]=*s++;
  }
  r->text[n]=0;
}
static inline void number(ApRow *r,ApWord value) {
  char d[11];
  d[10]=0;
  ApWord n=10;
  do { d[--n]='0'+value%10; } while ((value/=10));
  add(r,d+n);
}
static inline void pad(ApRow *r,ApWord length) {
  ApWord n=0,column=0;
  while (r->text[n]) {
    column+=((unsigned char)r->text[n]&192)!=128;
    ++n;
  }
  while (column++<length && n<AP_LINE-1) r->text[n++]=' ';
  r->text[n]=0;
}
static inline void show(ApCall *q,ApView *v) {
  moveBytes(q->data,v,sizeof *v);
  call(q,AP_PRESENT,sizeof *v,0,0);
}
static inline ApWord waitFor(ApCall *q,ApWord ticks) {
  call(q,AP_WAIT,0,ticks,0);
  return q->arg[0];
}
