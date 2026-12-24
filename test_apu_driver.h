// Test the same FAT layout and state machine as an installed SSD. No firmware
// or privileged instructions are needed for the simulated power cuts.
#include "bsd_lib.h"
#include "apu_store.h"
static U apuFailure,apuWrites,apuCut;
static int updateMedia(void *ctx,U at,U n,void *data,int write) {
  assert(ctx==systemDrive && at<ESP_SIZE && n && n<=ESP_SIZE-at);
  B *p=address(ESP_START+at,n);
  if (!write) { memcpy(data,p,n*512);return 1; }
  assert(((at==APU_SLOT1 || at==APU_SLOT2) && n<=APU_CLUSTERS) ||
         ((at==APU_STATE || at==APU_STATE+64) && n==1));
  if (++apuWrites==apuFailure) {
    U size=apuCut<n*512?apuCut:n*512-8;
    memcpy(p,data,size);
    return 0;
  }
  memcpy(p,data,n*512);
  return 1;
}
static U updateRead(char *name,B key[32]) {
  FILE *f=fopen(name,"rb");
  assert(f);
  U n=fread(apuImage,1,APU_LIMIT,f);
  assert(n>=APU_MIN && n<APU_LIMIT && feof(f));
  fclose(f);
  publisherDigest(apuImage+n-512,key);
  return n;
}
static int testApu(Drive *d) {
  ApuStore s;
  assert(apuOpen(&s,updateMedia,d));
  assert(s.current.generation==2 && !s.current.active && !s.current.peak && !apuWrites);
  B key[32],other[32];
  U n=updateRead("one.upd",key);
  assert(!apuLoad(&s,0) && !apuRetry(&s) && !apuConsume(&s) && !apuRollback(&s));
  assert(!apuConfirm(&s,0,2));
  memcpy(other,key,32);
  other[31]^=1;
  assert(!apuStage(&s,n,other));
  ApuBank parsed;
  for (U j=0;j<APU_MIN;j++) assert(!apuVerify(j,key,&parsed));
  assert(!apuVerify(APU_LIMIT+1,key,&parsed) && apuVerify(n,key,&parsed));
  U image=n-APU_TRAILER;
  assert(apuFeatures(apuImage,image)==(APU_BASE_IMAGE|APU_AID2));
  U off=0;
  while (off+27<=image && memcmp(apuImage+off,"APERTUM-APU1-INSTALLED\0AID2",27)) ++off;
  assert(off+27<=image);
  apuImage[off+26]^=1;
  assert(apuFeatures(apuImage,image)==APU_BASE_IMAGE && !apuVerify(n,key,&parsed));
  apuImage[off+26]^=1;
  assert(apuVerify(n,key,&parsed));
  for (U j=0;j<8;j++) {
    U offset=(U[]){0,63,512,n-528,n-520,n-512,n-256,n-1}[j];
    apuImage[offset]^=1;
    assert(!apuStage(&s,n,key));
    apuImage[offset]^=1;
  }
  assert(!apuWrites);
  for (U fault=1;fault<=2;fault++) for (U variant=0;variant<4;variant++) {
    apuCut=(U[]){0,1,173,~0u}[variant];
    apuFailure=fault;
    apuWrites=0;
    n=updateRead("one.upd",key);
    assert(!apuStage(&s,n,key));
    assert(apuOpen(&s,updateMedia,d) && !s.current.active && !s.current.trial && !s.current.peak);
  }
  apuFailure=apuWrites=0;
  assert(apuStage(&s,n,key) && s.current.trial && s.current.pending==1 && apuWrites==2);
  assert(!apuConfirm(&s,1,s.current.generation));
  apuCut=170;
  apuFailure=1;apuWrites=0;
  assert(!apuConsume(&s));
  assert(apuOpen(&s,updateMedia,d) && s.current.trial);
  apuFailure=0;
  assert(apuConsume(&s) && apuLoad(&s,1) && !s.current.trial);
  // No confirmation. A subsequent boot must select the factory image.
  assert(apuOpen(&s,updateMedia,d) && !s.current.active && !s.current.trial);
  assert(!apuStage(&s,n,key) && apuRetry(&s) && apuConsume(&s));
  assert(!apuConfirm(&s,1,s.current.generation-1) && !apuConfirm(&s,2,s.current.generation));
  assert(apuConfirm(&s,1,s.current.generation) && s.current.active==1 && !s.current.pending);
  n=updateRead("other.upd",other);
  assert(!apuStage(&s,n,other) && !apuStage(&s,n,key));
  for (U fault=1;fault<=2;fault++) {
    n=updateRead("two.upd",key);
    apuFailure=fault;apuWrites=0;
    assert(!apuStage(&s,n,key));
    assert(apuOpen(&s,updateMedia,d) && s.current.active==1 && apuLoad(&s,1));
  }
  apuFailure=0;
  n=updateRead("two.upd",key);
  assert(apuStage(&s,n,key) && apuConsume(&s) && apuLoad(&s,2));
  apuFailure=1;apuWrites=0;
  assert(!apuConfirm(&s,2,s.current.generation));
  assert(apuOpen(&s,updateMedia,d) && s.current.active==1 && !s.current.trial);
  apuFailure=0;
  assert(apuRetry(&s) && apuConsume(&s) && apuConfirm(&s,2,s.current.generation));
  assert(s.current.active==2 && s.current.previous==1 && s.current.peak==42);
  address(ESP_START+APU_SLOT2,1)[23]^=1;
  assert(!apuLoad(&s,2) && apuLoad(&s,1));
  assert(apuRollback(&s) && s.current.active==1 && !apuRollback(&s));
  address(ESP_START+APU_SLOT2,1)[23]^=1;
  assert(apuRollback(&s) && s.current.active==2);
  n=updateRead("one.upd",key);
  assert(!apuStage(&s,n,key));
  // A stray cross-link or a mismatch between FAT copies disables updates.
  U original=dword(address(ESP_START+32,1)+4*47);
  for (U i=0;i<2;i++) {
    ssd32(address(ESP_START+32+i*APU_FAT,1)+4*47,APU_CLUSTERS);
    assert(!apuOpen(&s,updateMedia,d));
  }
  for (U i=0;i<2;i++)
    ssd32(address(ESP_START+32+i*APU_FAT,1)+4*47,original);
  assert(apuOpen(&s,updateMedia,d));
  address(ESP_START+APU_DATA+2,1)[96+26]^=1;
  assert(!apuOpen(&s,updateMedia,d));
  address(ESP_START+APU_DATA+2,1)[96+26]^=1;
  address(ESP_START+APU_DATA+2,1)[64+20]^=1;
  assert(!apuOpen(&s,updateMedia,d));
  address(ESP_START+APU_DATA+2,1)[64+20]^=1;
  for (U i=0;i<2;i++) address(ESP_START+32+i*APU_FAT,1)[5*4]^=1;
  assert(!apuOpen(&s,updateMedia,d));
  for (U i=0;i<2;i++) address(ESP_START+32+i*APU_FAT,1)[5*4]^=1;
  assert(apuOpen(&s,updateMedia,d));
  address(ESP_START+APU_STATE,1)[37]^=1;
  assert(apuOpen(&s,updateMedia,d));
  address(ESP_START+APU_STATE+64,1)[37]^=1;
  assert(!apuOpen(&s,updateMedia,d));
  puts("PASS APU1 FAT layout, 12 interrupted writes, single trial, replay, key, rollback and corruption");
  return 0;
}
