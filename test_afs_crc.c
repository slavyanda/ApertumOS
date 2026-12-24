#include <string.h>
#include <stdio.h>
#include <assert.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "afs_crc.h"

static U serial(U previous,const B *p,U n) {
  U c=~previous;
  for (U i=0;i<n;i++) {
    c^=p[i];
    for (int j=0;j<8;j++) c=(c&1)?(c>>1)^0xedb88320u:c>>1;
  }
  return ~c;
}
int main(void) {
  B x[4099],y[4099];
  U seed=71;
  assert(checksum("123456789",9)==0xcbf43926);
  assert(!checksum(NULL,0));
  for (U j=0;j<sizeof x;j++) {
    seed=1664525u*seed+1013904223u;
    x[j]=y[j]=seed>>19;
  }
  for (U n=0;n<=sizeof x;n++) {
    U first=sizeof x-n;
    U want=serial(seed,x+first,n);
    assert(crcMore(seed,x+first,n)==want);
    U offset=n/3;
    U crc=crcMore(seed,x+first,offset);
    assert(crcMore(crc,x+first+offset,n-offset)==want);
    assert(same(x+first,y+first,n));
    if (!n) continue;
    U at=first+(n*97+53)%n;
    y[at]^=1;
    assert(!same(x+first,y+first,n));
    y[at]^=1;
  }
  puts("PASS IEEE CRC and streaming splits at 4100 lengths, unaligned index comparisons");
}
