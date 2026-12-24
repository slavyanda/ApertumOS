#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native/search_match.h"
static unsigned state=107;
static unsigned sample(void) {
  state=state*1664525u+1013904223u;
  return state>>8;
}

static unsigned exact(const unsigned char *p,unsigned n,const unsigned char *s,unsigned m) {
  for (unsigned j=0;j+m<=n;j++)
    if (!memcmp(p+j,s,m)) return j;
  return ~0u;
}

int main(void) {
  static unsigned char data[APD_INPUT];
  SearchPattern pattern;
  unsigned char term[APD_TERM+1];
  assert(!searchCompile(&pattern,term,0));
  assert(!searchCompile(&pattern,term,APD_TERM+1));
  assert(!searchCompile(&pattern,(const unsigned char *)"\xd0",1));
  assert(!searchCompile(&pattern,(const unsigned char *)"\x1f",1));
  const unsigned char mixed[]="Сводка. Ёлка ВЕТЕР AB";
  const unsigned char query[]="ёлКА ветер ab";
  assert(searchCompile(&pattern,query,sizeof query-1));
  assert(searchOffset(&pattern,mixed,sizeof mixed-1)==sizeof "Сводка. "-1);
  assert(searchOffset(&pattern,mixed,sizeof mixed-2)==~0u);
  memset(data,'a',sizeof data);
  memset(term,'a',sizeof term);
  term[APD_TERM-1]='b';
  assert(searchCompile(&pattern,term,APD_TERM));
  assert(searchOffset(&pattern,data,sizeof data)==~0u);
  data[APD_INPUT-1]='b';
  assert(searchOffset(&pattern,data,sizeof data)==APD_INPUT-APD_TERM);
  for (unsigned j=0;j<12500;j++) {
    unsigned n=sample()%512,m=sample()%APD_TERM+1;
    for (unsigned i=0;i<n;i++) data[i]='a'+sample()%4;
    for (unsigned i=0;i<m;i++) term[i]='a'+sample()%4;
    if (m<=n && (sample()&1)) memcpy(data+sample()%(1+n-m),term,m);
    assert(searchCompile(&pattern,term,m));
    assert(searchOffset(&pattern,data,n)==exact(data,n,term,m));
  }
  ApdQuery q={.version=APD_VERSION,.method=APD_INIT,.request=1};
  assert(searchReply(&q,NULL) && !searchReply(&q,NULL));
  q=(ApdQuery){.version=APD_VERSION,.method=APD_SCAN,.request=2,.uid=1,.pid=321,
               .name="TeSt.txt",.nameBytes=8,.term="test",.termBytes=4};
  assert(searchReply(&q,NULL) && q.result==APD_NAME);
  q.method=APD_SCAN;
  q.result=0;
  q.bytes=APD_INPUT+1;
  assert(!searchReply(&q,data));
  q.bytes=APD_INPUT;
  q.nameBytes=256;
  assert(!searchReply(&q,data));
  q.nameBytes=0;
  q.uid=32;
  assert(!searchReply(&q,data));
  puts("PASS APD1 transaction checks, 12500 reference comparisons, UTF-8 and worst prefixes");
}
