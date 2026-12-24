#include "apu_store.h"
// Only the installed EFI has this marker, allowing the offline signer and
// loader to distinguish it from Live media and the installer.
__attribute__((section(".apu1"),used)) const char apuMarker[]="APERTUM-APU1-INSTALLED\0AID2";
typedef struct {
  U revision;
  void *parent,*system,*device,*path,*reserved;
  U optionSize;
  void *options;
} ApuLoaded;
typedef struct {
  U media;
  B removable,present,partition,readOnly,cached;
  U bytes,align;
  L last;
} ApuMedium;
typedef struct { L revision; ApuMedium *medium; Fn reset,read,write,flush; } ApuBlock;
_Static_assert(__builtin_offsetof(ApuLoaded,options)==56 &&
               __builtin_offsetof(ApuMedium,last)==24,"UEFI x64 block and image protocols");
typedef struct { U tag,serial,generation,slot,revision,trial; } ApuRun;
static ApuRun apuRun;
enum { APU_HANDOFF=0x31555052 };

static int apuFirmwareIO(void *ctx,U at,U count,void *data,int write) {
  ApuBlock *dev=ctx;
  ApuMedium *m=dev->medium;
  if (!count || at>=ESP_SIZE || count>ESP_SIZE-at || !m->present) return 0;
  if (!write) return !dev->read(dev,m->media,(L)at,(L)count*512,data);
  // Pre-exit writes are restricted to consuming a single trial token.
  if (m->readOnly || count!=1 || (at!=APU_STATE && at!=APU_STATE+64) ||
      !dev->write || !dev->flush) return 0;
  return !dev->write(dev,m->media,(L)at,(L)512,data) && !dev->flush(dev);
}
static ApuLoaded *apuLoaded(Fn *bs,void *image) {
  U guid[]={0x5b1b31a1,0x11d29562,0xa0003f8e,0x3b7269c9};
  ApuLoaded *loaded=0;
  return bs[19](image,guid,&loaded)?0:loaded;
}
static void apuStart(void *image,Fn *bs,ApuStore *s,U slot,int trial) {
  if (!apuLoad(s,slot)) return;
  ApuBank b=s->current.banks[slot-1];
  void *child=0;
  if (bs[25](0,image,0,apuImage,(L)b.bytes-APU_TRAILER,&child) || !child) return;
  ApuLoaded *loaded=apuLoaded(bs,child);
  if (!loaded) { bs[28](child);return; }
  ApuRun run={APU_HANDOFF,s->current.serial,s->current.generation,slot,b.revision,trial};
  loaded->optionSize=sizeof run;
  loaded->options=&run;
  bs[26](child,0,0);
  // A working child never returns. An image rejected by firmware or a
  // pre-exit failure continues through the stable path below.
}
static void apuFirmware(void *image,Fn *bs) {
  ApuLoaded *loaded=apuLoaded(bs,image);
  if (!loaded) return;
  if (loaded->optionSize==sizeof(ApuRun) && loaded->options &&
      apsGet(loaded->options)==APU_HANDOFF) {
    memcpy(&apuRun,loaded->options,sizeof apuRun);
    return;
  }
  if (!loaded->device) return;
  U blockGuid[]={0x964e5b21,0x11d26459,0xa000398e,0x3b7269c9};
  ApuBlock *disk=0;
  if (bs[19](loaded->device,blockGuid,&disk) || !disk || !disk->medium || !disk->read)
    return;
  ApuMedium *m=disk->medium;
  if (!m->partition || m->last!=ESP_SIZE-1 || m->bytes!=512 ||
      m->align>4096 || (m->align&(m->align-1))) return;
  ApuStore s;
  if (!apuOpen(&s,apuFirmwareIO,disk)) return;
  if (s.current.trial && apuConsume(&s)) apuStart(image,bs,&s,s.current.pending,1);
  if (s.current.active) {
    apuStart(image,bs,&s,s.current.active,0);
    if (s.current.previous) apuStart(image,bs,&s,s.current.previous,0);
  }
  // Bank zero is the untouched EFI image already executing.
  apuRun=(ApuRun){.tag=APU_HANDOFF,.serial=s.current.serial,.generation=s.current.generation};
}
