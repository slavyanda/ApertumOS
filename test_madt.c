#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#define APERTUM_SMP
#include "acpi.h"

static void set32(B *p,U value) { memcpy(p,&value,4); }
static void set64(B *p,L value) { memcpy(p,&value,8); }
static void seal(B *m,U length) {
  set32(m+4,length);
  m[9]=0;
  B checksum=0;
  for (U j=0;j<length;j++) checksum+=m[j];
  m[9]=-checksum;
}
int main(void) {
  B m[512]={'A','P','I','C'};
  ApLayout out={0};
  set32(m+36,0xfee00000);
  for (U i=0;i<6;i++) {
    U k=44+8*i;
    m[k+1]=8;
    m[k+3]=i;
    set32(m+k+4,i==3?2:1);
  }
  m[92]=5; m[93]=12;
  set64(m+96,0x1fee00000ull);
  m[104]=9; m[105]=16;
  set32(m+108,257);
  set32(m+112,1);
  seal(m,120);
  assert(apParse(m,&out));
  assert(out.count==6 && out.ids[2]==2 && out.ids[3]==4 && out.ids[5]==257);
  assert(out.lapic==0x1fee00000ull);
  // Walk the actual EFI configuration array, including an XSDT entry.
  B efi[128]={0},entry[24]={0},rsdp[36]={0},xsdt[44]={'X','S','D','T'};
  set64(efi+104,1);
  set64(efi+112,(L)entry);
  set32(entry,0x8868e871);
  set64(entry+16,(L)rsdp);
  set64(rsdp,0x2052545020445352ull);
  rsdp[15]=2;
  set64(rsdp+24,(L)xsdt);
  set64(xsdt+36,(L)m);
  seal(xsdt,sizeof xsdt);
  powerInit(efi);
  assert(apLayout.count==6 && apLayout.lapic==out.lapic);
  m[9]^=1;
  assert(!apParse(m,&out));
  for (U len=36;len<52;len++) {
    seal(m,len);
    assert(!apParse(m,&out));
  }
  seal(m,120);
  m[55]=m[47]; seal(m,120);
  assert(!apParse(m,&out));
  m[55]=1;
  for (U len=0;len<=255;len++) {
    m[105]=len; seal(m,120);
    assert(apParse(m,&out)==(len==16));
  }
  m[105]=16;
  set64(m+96,1);
  seal(m,120);
  assert(!apParse(m,&out));
  set64(m+96,0xfee00000);
  for (U i=0;i<30;i++) {
    B *p=m+120+8*i;
    p[1]=8; p[3]=16+i;
    set32(p+4,1);
  }
  seal(m,360);
  assert(apParse(m,&out) && out.count==SMP_LIMIT && out.available==36);
  puts("PASS MADT, EFI XSDT, xAPIC, x2APIC, disabled and duplicate IDs, bounds and override");
}
