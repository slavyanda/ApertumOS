// Shared fixed-address ABI for built-in APN1 and signature-checked APX1.
// No user-selected entry point, dynamic linker or load-time relocations.
typedef struct {
  NativeRegs regs;
  NativeFx fx;
  UserSpace *space;
  B *image;
  U bytes, calls, preemptions, imagePages, pendingFp;
} NativeTask;
typedef struct { const B *data; L size; } NativeImage;

static void nativeDrop(NativeTask *t) {
  userDestroy(t->space);
  if (t->image) dropPages(t->image);
  memset(t,0,sizeof *t);
}

static int nativeStart(NativeTask *t,NativeImage bin) {
  if (!userReady() || t->space || !bin.data || bin.size<16) return 0;
  U header[4];
  memcpy(header,bin.data,16);
  U code=header[1], constants=header[2];
  if (header[0]!=0x314e5041 || header[3] || !code ||
      code>(NATIVE_CONST-UV_CODE-1)*PAGE_BYTES ||
      constants>(UV_DATA-NATIVE_CONST-1)*PAGE_BYTES ||
      code+constants+16!=bin.size) return 0;
  U rx=(code+PAGE_BYTES-1)/PAGE_BYTES, ro=(constants+PAGE_BYTES-1)/PAGE_BYTES;
  B *text=newPages(rx+ro,1,PAGE_LIMIT);
  if (!text) return 0;
  UserSpace *s=userCreate(text,rx);
  if (!s) { dropPages(text); return 0; }
  memcpy(text,bin.data+16,code);
  memcpy(text+rx*PAGE_BYTES,bin.data+16+code,constants);
  userMap(s,NATIVE_CONST,text+rx*PAGE_BYTES,ro,nxBit);
  // SYSV entry. The stack starts with a return to the int 80 exit stub.
  L gate=userVA(UV_GATE);
  memcpy(s->stack+sizeof s->stack-8,&gate,8);
  *t=(NativeTask){
    .regs={.ip=userVA(UV_CODE), .sp=userVA(UV_STACK+USER_STACK)-8,
           .di=userVA(UV_DATA), .si=userVA(UV_RAM), .dx=userVA(UV_PACKAGE)},
    .fx={.control=0x037f,.mxcsr=0x1f80},
    .space=s,.image=text,.bytes=code,.imagePages=rx+ro
  };
  return 1;
}

// Resume until the process issues a request, yields to IRQ0, returns or
// faults. The caller owns cleanup. No guest-provided virtual pointers are
// dereferenced by the kernel on any path, including malformed replies.
static int nativeRunnable(NativeTask *t,U budget) {
  if (!userReady() || !t->space || !budget || nativeActive || userSavedStack ||
      t->regs.ip-userVA(UV_CODE)>=t->bytes ||
      t->regs.sp<userVA(UV_STACK) || t->regs.sp>=userVA(UV_STACK+USER_STACK))
    return 0;
  t->regs.fx=&t->fx;
  return 1;
}
static int nativeRecord(NativeTask *t,int trap) {
  // A virtual CPU can set the exception status without delivering #XM.
  // Never accept a syscall with a pending, unmasked numerical exception.
  // Masked inexact results (including the standard C defaults) are valid.
  t->pendingFp=0;
  if (!trap || trap==NATIVE_CALL || trap==NATIVE_QUANTUM) {
    U mx=t->fx.mxcsr;
    if (t->fx.status&~t->fx.control&63u) t->pendingFp=16;
    else if (mx&~(mx>>7)&63u) t->pendingFp=19;
    if (t->pendingFp) return t->pendingFp;
  }
  // Reject invalid resumptions before servicing a request. In particular
  // a damaged user stack or a call past the image cannot commit a write.
  if (trap==NATIVE_CALL) {
    if (!nativeRunnable(t,1)) return USER_DENIED;
    ++t->calls;
  }
  if (trap==NATIVE_QUANTUM) {
    ++t->preemptions;
    // The timer can interrupt immediately after the final RET, with the
    // stack already empty and the next IP at the read-only exit gate.
    if (t->regs.ip==userVA(UV_GATE) && t->regs.sp==userVA(UV_STACK+USER_STACK)) return 0;
  }
  return trap;
}

static int nativeResume(NativeTask *t,U budget) {
  if (!nativeRunnable(t,budget)) return USER_DENIED;
  return nativeRecord(t,userResume(t->space,&t->regs,budget));
}

#ifdef APERTUM_PARALLEL
// One entry per slot per round. Each task owns its code, tables, stack,
// data and call page. No kernel service touches the requests until every
// assigned CPU has returned to the kernel and published its registers.
enum { NATIVE_BATCH=12 };
static U nativeApSlices, nativeApSwitches;
static void nativeRunGroup(NativeTask *tasks,U ready,int *traps,U budget) {
  UserJob jobs[NATIVE_BATCH]={0};
  U local=ready;
  for (U i=0;i<NATIVE_BATCH;i++) {
    U bit=1u<<i;
    if (!(ready&bit)) continue;
    NativeTask *t=tasks+i;
    if (!nativeRunnable(t,budget)) {
      traps[i]=USER_DENIED;
      local&=~bit;
      continue;
    }
    if (userApCount && (ready>>(i+1)) &&
        userRemoteSubmit(jobs+i,t->space,t->regs,budget)) {
      local&=~bit;
      ++nativeApSlices;
    }
  }
  for (U i=0;i<NATIVE_BATCH;i++) if (local&(1u<<i))
    traps[i]=nativeResume(tasks+i,budget);
  for (U i=0;i<NATIVE_BATCH;i++) if (jobs[i].ticket) {
    int trap=userRemoteRetire(jobs+i);
    tasks[i].regs=jobs[i].regs;
    traps[i]=nativeRecord(tasks+i,trap);
    if (traps[i]==NATIVE_QUANTUM) ++nativeApSwitches;
  }
}
#endif

#define NATIVE_EMBED(name) \
  asm(".section .rdata,\"dr\"\n" \
      ".globl " #name "Program, " #name "End\n" \
      #name "Program:\n .incbin \"" #name ".apn\"\n " #name "End:\n .text"); \
  extern const B name##Program[],name##End[]
#define NATIVE_IMAGE(name) ((NativeImage){name##Program,(L)name##End-(L)name##Program})

#include "native_text.h"
