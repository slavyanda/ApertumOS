#ifndef APERTUM_FLOW_PLAN
#define APERTUM_FLOW_PLAN
#include "native/flow_api.h"
typedef struct {
  ApFilter stage[APF_STAGES];
  U count,echo;
  char source[LINE],target[256];
} FlowPlan;

// Commands are parsed exactly once, at submission. Quotes protect literal
// separators. File contents and replies never enter this parser.
static char *flowPart(char **cursor,char *separator) {
  char *s=*cursor;
  while (*s==' ') ++s;
  char *start=s,*out=s,*end=s;
  int quoted=0;
  while (*s) {
    char c=*s;
    if (!quoted && (c=='|' || c=='>')) break;
    ++s;
    if (c=='"') { quoted=!quoted; continue; }
    *out++=c;
    if (quoted || c!=' ') end=out;
  }
  if (quoted) return 0;
  *separator=*s;
  *cursor=s+!!*s;
  *end=0;
  return start;
}
static int flowStep(ApFilter *f,char *s) {
  char *argument=s;
  while (*argument && *argument!=' ') ++argument;
  if (*argument) *argument++=0;
  while (*argument==' ') ++argument;
  U n=length(argument);
  if (eq(s,"grep") || eq(s,"reject")) {
    if (!n || n>APF_PATTERN) return 0;
    f->op=eq(s,"grep")?APF_MATCH:APF_REJECT;
    f->bytes=n;
    memcpy(f->pattern,argument,n);
  } else if (eq(s,"head") || eq(s,"tail")) {
    int value=n?decimal(argument):10;
    if (value<0 || value>APF_LIMIT) return 0;
    f->op=eq(s,"head")?APF_HEAD:APF_TAIL;
    f->value=value;
  } else if (eq(s,"sort") || eq(s,"uniq")) {
    f->op=eq(s,"sort")?APF_SORT:APF_UNIQ;
    if (n && !eq(argument,f->op==APF_SORT?"-r":"-c")) return 0;
    f->value=!!n;
  } else if (eq(s,"wc")) {
    f->op=APF_COUNT;
    if (!n) f->value=0;
    else if (eq(argument,"-l")) f->value=1;
    else if (eq(argument,"-w")) f->value=2;
    else if (eq(argument,"-c")) f->value=3;
    else if (eq(argument,"-m")) f->value=4;
    else return 0;
  } else {
    if (n) return 0;
    if (eq(s,"upper")) f->op=APF_UPPER;
    else if (eq(s,"lower")) f->op=APF_LOWER;
    else if (eq(s,"nl")) f->op=APF_LINES;
    else if (eq(s,"reverse")) f->op=APF_REVERSE;
    else return 0;
  }
  return 1;
}
static int flowParse(FlowPlan *plan,char *text,int echo) {
  memset(plan,0,sizeof *plan);
  if ((U)length(text)>=LINE) return 0;
  char buffer[LINE],separator;
  memcpy(buffer,text,length(text)+1);
  char *s=buffer;
  char *part=flowPart(&s,&separator);
  if (!part || (!echo && (!*part || length(part)>255))) return 0;
  plan->echo=echo;
  memcpy(plan->source,part,length(part)+1);
  while (separator=='|') {
    part=flowPart(&s,&separator);
    if (!part || !*part || plan->count==APF_STAGES || !flowStep(plan->stage+plan->count,part))
      return 0;
    plan->count++;
  }
  if (separator=='>') {
    part=flowPart(&s,&separator);
    if (!part || !*part || separator || length(part)>255) return 0;
    memcpy(plan->target,part,length(part)+1);
  }
  if (!plan->count) plan->stage[plan->count++].op=APF_COPY;
  return !separator;
}
#endif
