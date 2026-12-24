#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int U;
enum { LINE=768 };
static int length(const char *s) { return strlen(s); }
static int eq(const char *a,const char *b) { return !strcmp(a,b); }
static int decimal(char *s) {
  int value=0;
  if (!*s) return -1;
  for (;*s;s++) {
    if (*s<'0' || *s>'9' || value>10000000) return -1;
    value=value*10+*s-'0';
  }
  return value;
}
#include "flow_plan.h"
#include "native/flow_ops.h"

static FlowByte data[2][APF_LIMIT];
static U words[APF_LIMIT*2];
static ApFlow f={.version=APF_VERSION,.job=1,.pid=0x20000001,.uid=31};
static ApFlowReply r;
static U nextWord=98989;
static U choice(void) { return nextWord=nextWord*1664525u+1013904223u; }

static void check(char *command,char *input,char *expected) {
  FlowPlan plan;
  assert(flowParse(&plan,command,0));
  strcpy((char *)data[0],input);
  U n=strlen(input);
  for (U i=0;i<plan.count;i++) {
    f.stage=i;
    f.bytes=n;
    f.filter=plan.stage[i];
    f.words=APF_LIMIT*2;
    flowTransform(&r,&f,data[i%2],data[1-i%2],words);
    assert(flowValid(&f,&r) && !r.status);
    n=r.bytes;
  }
  assert(n==strlen(expected) && !memcmp(data[plan.count%2],expected,n));
}
static int compare(const void *a,const void *b) {
  return strcmp(*(const char *const *)a,*(const char *const *)b);
}
static void randomLines(void) {
  char input[8192],output[8192],values[128][48],*order[128];
  for (U trial=0;trial<2500;trial++) {
    U n=choice()%128,src=0,dst=0;
    input[0]=output[0]=0;
    for (U i=0;i<n;i++) {
      order[i]=values[i];
      U count=choice()%47;
      for (U j=0;j<count;j++) values[i][j]=(choice()>>16)%6+'A';
      values[i][count]=0;
      src+=sprintf(input+src,"%s\n",order[i]);
    }
    qsort(order,n,sizeof *order,compare);
    for (U i=0;i<n;i++) dst+=sprintf(output+dst,"%s\n",order[i]);
    check("file | sort",input,output);
    dst=0;
    for (U i=0;i<n;i++) dst+=sprintf(output+dst,"%s\n",order[n-i-1]);
    check("file | sort -r",input,output);
  }
}
int main(void) {
  FlowPlan plan;
  assert(flowParse(&plan,"\"a|b\"|grep \"c>d\"|sort|uniq -c > \"out file\"",0));
  assert(eq(plan.source,"a|b") && eq(plan.target,"out file") && plan.count==3);
  assert(plan.stage[0].bytes==3 && !memcmp(plan.stage[0].pattern,"c>d",3));
  assert(flowParse(&plan,"one two three | upper",1) && plan.echo);
  char *bad[]={"","x|foo","x|","x>","x | | wc","x|sort -x","a>q>r","a|wc hello",
               "a | grep","a | head -1","a|tail 123456789012","a>out | wc","a\"",
               "a|nl|nl|nl|nl|nl|nl|nl|nl|nl"};
  for (U i=0;i<sizeof bad/sizeof *bad;i++) assert(!flowParse(&plan,bad[i],0));
  check("x | grep Ёж | lower | sort | uniq -c | nl","Ёж\nКот\nёж\nЁЖ","1 3 ёж\n");
  check("x|upper|lower","ЁяАБВГДabcxyz!","ёяабвгдabcxyz!");
  check("x|reject игла|reverse|tail 2|head 1","1\n2\nИгла\n3","2\n");
  check("x|wc","one two\nthree","1 3 13\n");
  check("x|wc -c","ёж","4\n");
  check("x|wc -m","ёж","2\n");
  check("x|grep hello|wc -l","world","0\n");
  check("file|head 0","line","");
  check("file|tail 0","line\n","");
  check("file|sort","","");
  check("file|sort|uniq -c","\nZ\n\nx\nZ","2 \n2 Z\n1 x\n");
  check("file|uniq","alpha\nalpha\nbeta\nalpha","alpha\nbeta\nalpha\n");
  check("file|head 3|tail 2|reverse","abc\ndef\nghi\njkl","ghi\ndef\n");
  randomLines();
  memset(data[0],'\n',APF_LIMIT);
  f.filter=(ApFilter){.op=APF_SORT};
  f.bytes=APF_LIMIT-1;
  f.words=2*f.bytes;
  flowTransform(&r,&f,data[0],data[1],words);
  assert(flowValid(&f,&r) && r.status==APF_OK && r.bytes==APF_LIMIT-1);
  f.words--;
  flowTransform(&r,&f,data[0],data[1],words);
  assert(flowValid(&f,&r) && r.status==APF_BAD);
  f.filter.op=APF_LINES;
  flowTransform(&r,&f,data[0],data[1],words);
  assert(flowValid(&f,&r) && r.status==APF_FULL && !r.bytes);
  for (U i=0;i<sizeof r;i++) {
    ((FlowByte *)&r)[i]^=255;
    assert(!flowValid(&f,&r));
    ((FlowByte *)&r)[i]^=255;
  }
  for (U k=0;k<20000;k++) {
    char text[LINE+2];
    U n=choice()%(LINE+1);
    for (U j=0;j<n;j++) text[j]=" |>A\x22q"[(choice()>>17)%6];
    text[n]=0;
    flowParse(&plan,text,k%2);
  }
  puts("PASS APF1 eight-stage parser, 20000 mutations, 5000 sorts, Cyrillic, 131071 lines and overflow");
}
