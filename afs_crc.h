// CRC-32 (IEEE) in the existing AFS byte order. The tables are populated
// on the BSP before any checksum job can be sent to a worker.
static U afsTable[8][256];
static void crcInit(void) {
  if (afsTable[0][1]) return;
  for (U j=0;j<256;j++) {
    U c=j;
    for (U k=0;k<8;k++) c=(c>>1)^(0xedb88320u & -(c&1));
    afsTable[0][j]=c;
  }
  for (U k=1;k<8;k++) for (U j=0;j<256;j++) {
    U c=afsTable[k-1][j];
    afsTable[k][j]=afsTable[0][c&255]^(c>>8);
  }
}
static U crcMore(U previous,const void *data,U n) {
  crcInit();
  const B *p=data;
  U c=~previous;
  while (n>=8) {
    U x,y;
    __builtin_memcpy(&x,p,4);
    __builtin_memcpy(&y,p+4,4);
    x^=c;
    c=afsTable[7][x&255]^afsTable[6][(x>>8)&255]^
      afsTable[5][(x>>16)&255]^afsTable[4][x>>24]^
      afsTable[3][y&255]^afsTable[2][(y>>8)&255]^
      afsTable[1][(y>>16)&255]^afsTable[0][y>>24];
    p+=8;
    n-=8;
  }
  while (n--) c=afsTable[0][(c^*p++)&255]^(c>>8);
  return ~c;
}
static U checksum(const void *data,U n) { return crcMore(0,data,n); }

// Compare unaligned ranges without reading before or beyond their ends.
// All loads are from ordinary RAM. MMIO must use device-specific accessors.
static int same(const void *a,const void *b,U n) {
  const B *x=a,*y=b;
  while (n>=32) {
    L u[4],v[4];
    __builtin_memcpy(u,x,32);
    __builtin_memcpy(v,y,32);
    if (((u[0]^v[0])|(u[1]^v[1])|(u[2]^v[2])|(u[3]^v[3]))) return 0;
    x+=32; y+=32; n-=32;
  }
  while (n--) if (*x++!=*y++) return 0;
  return 1;
}
