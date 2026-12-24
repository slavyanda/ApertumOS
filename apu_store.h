#ifndef APERTUM_APU_STORE
#define APERTUM_APU_STORE
#include "apu_layout.h"
#include "publisher.h"
// Storage-neutral update logic used by the EFI entry point, kernel and tests.
// All I/O is relative to the selected ESP. One outstanding request. Firmware
// reads a verified image, never a path from another disk's BootOrder.
typedef int (*ApuIO)(void *,U,U,void *,int);
typedef struct {
  ApuIO io;
  void *context;
  ApuJournal current;
  U copy;
} ApuStore;
enum { APU_TRAILER=528, APU_MIN=4096+APU_TRAILER };
static B apuImage[APU_LIMIT] __attribute__((aligned(4096)));
static B apuSector[4096] __attribute__((aligned(4096)));
static B apuFat[APU_FAT*512] __attribute__((aligned(4096)));

static int apuAllowed(ApuJournal *j,U serial) {
  if (j->magic!=APU_MAGIC || j->serial!=serial || checksum(j,508)!=j->crc ||
      j->active>2 || j->previous>2 || j->pending>2 || j->trial>1 ||
      (!j->pending && j->trial) || j->peak>2147483647 ||
      (j->active && j->previous==j->active) ||
      (j->pending && (j->previous==j->pending || j->active==j->pending))) return 0;
  U peak=0;
  for (U slot=1;slot<=2;slot++) {
    ApuBank *b=&j->banks[slot-1];
    if (!b->revision) {
      if (b->bytes || slot==j->active || slot==j->pending || slot==j->previous) return 0;
      continue;
    }
    if (b->bytes<APU_MIN || b->bytes>APU_LIMIT || b->revision>j->peak) return 0;
    if (slot==j->pending && b->revision!=j->peak) return 0;
    if (b->revision>peak) peak=b->revision;
  }
  return peak==j->peak;
}
static int apuReadSector(ApuStore *s,U at) {
  return at<ESP_SIZE && s->io(s->context,at,1,apuSector,0);
}
static U apu16(const B *p) { return p[0]|((U)p[1]<<8); }
// Reject a moved, fragmented, shortened, or cross-linked bank. Check both
// FATs, the immutable boot path and the fixed directory entries before writes.
static int apuLayout(ApuStore *s,U *serial) {
  B *b=apuSector;
  if (!apuReadSector(s,0) || memcmp(b+3,"APERTUM ",8) || apu16(b+11)!=512 ||
      b[13]!=1 || apu16(b+14)!=32 || b[16]!=2 || apsGet(b+28)!=ESP_START ||
      apsGet(b+32)!=ESP_SIZE || apsGet(b+36)!=APU_FAT || apsGet(b+44)!=2 ||
      memcmp(b+82,"FAT32   ",8) || apu16(b+510)!=0xaa55) return 0;
  *serial=apsGet(b+67);
  if (!*serial || !apuReadSector(s,APU_DATA) || memcmp(b+32,"EFI        ",11) ||
      b[43]!=16 || apu16(b+52) || apu16(b+58)!=3 ||
      !apuReadSector(s,APU_DATA+1) || memcmp(b+64,"BOOT       ",11) ||
      b[75]!=16 || apu16(b+84) || apu16(b+90)!=4 ||
      !apuReadSector(s,APU_DATA+2) || memcmp(b+64,"BOOTX64 EFI",11) ||
      (b[75]&0x18) || apu16(b+84) || apu16(b+90)!=5 ||
      apsGet(b+92)<4096 || apsGet(b+92)>(APU_CLUSTERS-5)*512) return 0;
  U end=5+(apsGet(b+92)+511)/512;
  for (U j=0;j<4;j++) {
    B *p=b+96+32*j;
    if (memcmp(p,apuNames[j],11) || p[11]!=7 || apu16(p+20) ||
        apu16(p+26)!=apuCluster(j) || apsGet(p+28)!=(j<2?APU_LIMIT:512)) return 0;
  }
  if (!s->io(s->context,32,APU_FAT,apuFat,0)) return 0;
  for (U j=0;j<APU_FAT;j+=8)
    if (!s->io(s->context,32+APU_FAT+j,8,b,0) ||
        memcmp(apuFat+j*512,b,4096)) return 0;
  for (U c=2;c<ESP_SIZE-APU_DATA+2;c++) {
    U v=apsGet(apuFat+4*c)&0xfffffff;
    if (c<end) {
      if (c<5 || c+1==end) {
        if (v<0xffffff8) return 0;
      } else if (v!=c+1) return 0;
    } else if (c>=APU_CLUSTERS && c<APU_JOURNAL) {
      if (c==2*APU_CLUSTERS-1 || c==APU_JOURNAL-1) {
        if (v<0xffffff8) return 0;
      } else if (v!=c+1) return 0;
    } else if (c==APU_JOURNAL || c==APU_JOURNAL+64) {
      if (v<0xffffff8) return 0;
    } else if ((v>=APU_CLUSTERS && v<=APU_JOURNAL) || v==APU_JOURNAL+64) return 0;
  }
  return 1;
}
static int apuOpen(ApuStore *s,ApuIO io,void *context) {
  *s=(ApuStore){.io=io,.context=context};
  U serial;
  if (!apuLayout(s,&serial)) return 0;
  int found=0;
  for (U copy=0;copy<2;copy++) {
    if (!apuReadSector(s,APU_STATE+64*copy)) return 0;
    ApuJournal a;
    memcpy(&a,apuSector,sizeof a);
    if (!apuAllowed(&a,serial)) continue;
    if (!found || (int)(a.generation-s->current.generation)>0) {
      s->current=a;
      s->copy=copy;
      found=1;
    }
  }
  return found;
}
static int apuSave(ApuStore *s,ApuJournal next) {
  U at=APU_STATE+64*(1-s->copy);
  next.generation=s->current.generation+1;
  next.crc=checksum(&next,508);
  if (!apuAllowed(&next,s->current.serial)) return 0;
  memcpy(apuSector,&next,sizeof next);
  if (!s->io(s->context,at,1,apuSector,1) || !apuReadSector(s,at) ||
      memcmp(&next,apuSector,sizeof next)) return 0;
  s->current=next;
  s->copy=1-s->copy;
  return 1;
}
// Keep the first 22 bytes readable by Native 13. Only an installed image
// declaring AID2 in this signed section supports the 32-user directory.
enum { APU_BASE_IMAGE=1, APU_AID2=2 };
static int apuFeatures(const B *p,U n) {
  if (n<4096 || p[0]!='M' || p[1]!='Z') return 0;
  U at=apsGet(p+60);
  if (at<64 || at>n-264 || apsGet(p+at)!=0x4550 ||
      apu16(p+at+4)!=0x8664 || apu16(p+at+24)!=0x20b ||
      apu16(p+at+92)!=10) return 0;
  U count=apsGet(p+at+4)>>16,header=apsGet(p+at+20)&65535;
  if (header<112 || count<1 || count>32 || n-at-24<header+count*40) return 0;
  int found=0;
  for (U i=0;i<count;i++) {
    const B *q=p+at+24+header+40*i;
    U bytes=apsGet(q+16),offset=apsGet(q+20);
    if (offset>n || bytes>n-offset) return 0;
    if (!memcmp(q,".apu1\0\0\0",8) && bytes>=22 && !memcmp(p+offset,"APERTUM-APU1-INSTALLED",22))
    {
      if (found) return 0;
      found=APU_BASE_IMAGE;
      if (bytes>=27 && !memcmp(p+offset+22,"\0AID2",5)) found|=APU_AID2;
    }
  }
  return found;
}
// APU1 and APS1 use different signed magic values and payload validators.
// Digesting the full file binds the journal to exactly the image staged.
static int apuVerify(U bytes,const B *pin,ApuBank *result) {
  if (bytes<APU_MIN || bytes>APU_LIMIT) return 0;
  U n=bytes-APU_TRAILER;
  B *p=apuImage+n;
  U revision=apsGet(p+8);
  if (apsGet(p)!=0x31555041 || apsGet(p+4)!=1 || apsGet(p+12)!=n ||
      !revision || revision>2147483647 || !publisherVerify(apuImage,bytes,pin) ||
      !(apuFeatures(apuImage,n)&APU_BASE_IMAGE)) return 0;
  *result=(ApuBank){.bytes=bytes,.revision=revision};
  br_sha256_context h;
  br_sha256_init(&h);
  br_sha256_update(&h,apuImage,bytes);
  br_sha256_out(&h,result->digest);
  return 1;
}
static int apuReadBank(ApuStore *s,U slot,ApuBank bank,const B *key) {
  if (!slot || slot>2 || bank.bytes<APU_MIN || bank.bytes>APU_LIMIT) return 0;
  ApuBank read;
  return s->io(s->context,slot==1?APU_SLOT1:APU_SLOT2,(bank.bytes+511)/512,apuImage,0)
         && apuVerify(bank.bytes,key,&read) && !memcmp(&read,&bank,sizeof bank);
}
static int apuLoad(ApuStore *s,U slot) {
  return slot && slot<=2 && apuReadBank(s,slot,s->current.banks[slot-1],s->current.key);
}
static int apuStage(ApuStore *s,U bytes,const B *key) {
  ApuJournal next=s->current;
  ApuBank bank;
  if ((next.peak && __timingsafe_bcmp(next.key,key,32)) ||
      !apuVerify(bytes,key,&bank) || bank.revision<=next.peak || next.trial) return 0;
  U target=next.active==1?2:1;
  U sectors=(bytes+511)/512;
  memset(apuImage+bytes,0,sectors*512-bytes);
  if (!s->io(s->context,target==1?APU_SLOT1:APU_SLOT2,sectors,apuImage,1) ||
      !apuReadBank(s,target,bank,key)) return 0;
  next.banks[target-1]=bank;
  next.peak=bank.revision;
  memcpy(next.key,key,32);
  next.previous=0;
  next.pending=target;
  next.trial=1;
  return apuSave(s,next);
}
static int apuConsume(ApuStore *s) {
  if (!s->current.trial) return 0;
  ApuJournal next=s->current;
  next.trial=0;
  return apuSave(s,next);
}
static int apuConfirm(ApuStore *s,U running,U generation) {
  ApuJournal next=s->current;
  if (!running || next.trial || running!=next.pending || next.generation!=generation ||
      !apuLoad(s,running)) return 0;
  next.previous=next.active;
  next.active=running;
  next.pending=0;
  return apuSave(s,next);
}
static int apuRollback(ApuStore *s) {
  ApuJournal next=s->current;
  if (next.trial || (!next.active && !next.previous) ||
      (next.previous && !apuLoad(s,next.previous))) return 0;
  U old=next.active;
  next.active=next.previous;
  next.previous=old;
  next.pending=0;
  return apuSave(s,next);
}
static int apuRetry(ApuStore *s) {
  ApuJournal next=s->current;
  if (next.trial || !next.pending || !apuLoad(s,next.pending)) return 0;
  next.trial=1;
  return apuSave(s,next);
}
#endif
