// ApertumOS native ICH9 AHCI, x86-64, direct DMA, single outstanding slot.
// No UEFI calls after ExitBootServices. Only 00:1f.2 / port 0 on q35.
enum {
  PX_CLB=0, PX_CLBU=1, PX_FB=2, PX_FBU=3, PX_IS=4, PX_IE=5, PX_CMD=6,
  PX_TFD=8, PX_SIG=9, PX_SSTS=10, PX_SERR=12, PX_SACT=13, PX_CI=14,
  PX_ST=1, PX_FRE=16, PX_FR=0x4000, PX_CR=0x8000,
  ATA_IDENTIFY=0xec, ATA_READ_EXT=0x25, ATA_WRITE_EXT=0x35, ATA_FLUSH_EXT=0xea
};
static volatile U *sataPort;
static U sataBlocks;
static U sataList[256] __attribute__((aligned(1024)));
static B sataFis[256] __attribute__((aligned(256)));
static U sataTable[64] __attribute__((aligned(128)));
static B sataBounce[65536] __attribute__((aligned(4096)));
static int sataWait(U reg,U mask){
  for(U i=0;i<2000000;i++){
    if(!(sataPort[reg]&mask))return 1;
    asm volatile("pause");
  }
  return 0;
}
static void sataAddr(volatile U *pair,void *address){
  pair[0]=(U)(L)address;
  pair[1]=(U)((L)address>>32);
}
static int sataIssue(U cmd,U lba,U count){
  volatile U *p=sataPort;
  if(!p||count>sizeof sataBounce/512 || (p[PX_SSTS]&15)!=3 ||
     p[PX_CI] || p[PX_SACT] || !sataWait(PX_TFD,0x88))return 0;
  memset(sataList,0,32);
  memset(sataTable,0,sizeof sataTable);
  sataList[0]=5u|(cmd==ATA_WRITE_EXT?64u:0)|(count?1u<<16:0);
  sataAddr(sataList+2,sataTable);
  // Register host-to-device FIS, command bit, LBA48 for DMA EXT.
  B *f=(B*)sataTable;
  f[0]=0x27; f[1]=0x80; f[2]=cmd;
  if(cmd==ATA_READ_EXT||cmd==ATA_WRITE_EXT){
    f[4]=lba; f[5]=lba>>8; f[6]=lba>>16; f[7]=64;
    f[8]=lba>>24; f[12]=count;
  }
  if(count){
    sataAddr(sataTable+32,sataBounce);
    sataTable[35]=count*512-1;
  }
  p[PX_IS]=~0u;
  p[PX_SERR]=~0u;
  asm volatile("mfence":::"memory");
  p[PX_CI]=1;
  int ok=sataWait(PX_CI,1);
  asm volatile("mfence":::"memory");
  // Abort rather than reusing a DMA buffer still owned by the controller.
  if(!ok || (p[PX_IS]&0x7d000000) || (p[PX_TFD]&0xa9) ||
     *(volatile U*)(sataList+1)!=count*512) {
    p[PX_CMD]&=~PX_ST;
    sataWait(PX_CMD,PX_CR);
    sataPort=0;
    return 0;
  }
  return 1;
}
static int sataProbe(void){
  if(sataBlocks)return sataPort!=0;
  if(!ich9Present())return 0;
  U bar=pciRead(ICH9+0x24);
  if((bar&15)||bar<0x100000||bar>0xfffff000u)return 0;
  U pc=pciRead(ICH9+4);
  asm volatile("outw %%ax,%%dx"::"a"(pc|6),"d"(0xcfc):"memory");
  volatile U *hba=(volatile U*)(L)bar;
  if(!(hba[3]&1) || (hba[1]&1))return 0;
  if(!(hba[0]&0x80000000u) && (((L)(sataList+256)|(L)(sataFis+256)|
         (L)(sataTable+64)|(L)(sataBounce+sizeof sataBounce))>>32))return 0;
  hba[1]=(hba[1]|0x80000000u)&~2u;
  volatile U *p=sataPort=hba+0x100/4;
  if((p[PX_SSTS]&15)!=3 || p[PX_SIG]!=0x00000101 || p[PX_CI] || p[PX_SACT])return 0;
  p[PX_IE]=0;
  p[PX_CMD]&=~PX_ST;
  if(!sataWait(PX_CMD,PX_CR))return 0;
  p[PX_CMD]&=~PX_FRE;
  if(!sataWait(PX_CMD,PX_FR))return 0;
  memset(sataList,0,sizeof sataList);
  memset(sataFis,0,sizeof sataFis);
  sataAddr(p+PX_CLB,sataList);
  sataAddr(p+PX_FB,sataFis);
  p[PX_SERR]=~0u;
  p[PX_IS]=~0u;
  hba[2]=1;
  asm volatile("mfence":::"memory");
  p[PX_CMD]|=PX_FRE;
  p[PX_CMD]|=PX_ST;
  if(!sataIssue(ATA_IDENTIFY,0,1))return 0;
  // IDENTIFY words 83, 100..103, 106 and 117..118. Reject non-512 LBAs.
  L n=qword(sataBounce+200);
  U dim=dword(sataBounce+212)&65535;
  if(!(sataBounce[167]&4) || n<AOS_BLOCKS || n>SATA_LIMIT ||
     ((dim&0xd000)==0x5000 && dword(sataBounce+234)!=256))return 0;
  sataBlocks=(U)n;
  return 1;
}
static int sataIO(U lba,void *data,U n,int write){
  B *q=data;
  if(!sataPort||!n||lba>=sataBlocks||n>sataBlocks-lba)return 0;
  while(n){
    U part=n>128?128:n;
    if(write)memcpy(sataBounce,q,part*512);
    if(!sataIssue(write?ATA_WRITE_EXT:ATA_READ_EXT,lba,part))return 0;
    if(!write)memcpy(q,sataBounce,part*512);
    q+=part*512;
    lba+=part;
    n-=part;
  }
  return !write||sataIssue(ATA_FLUSH_EXT,0,0);
}
