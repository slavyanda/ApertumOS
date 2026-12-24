// Fixed layout for programs linked into the Native system. Only embedded,
// build-validated executables can be started. No disk-supplied entry point.
typedef struct {
  NativeRegs regs;
  UserSpace *space;
  B *image;
  U bytes, calls, preemptions;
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
    .space=s,.image=text,.bytes=code
  };
  return 1;
}

// Resume until the process issues a request, yields to IRQ0, returns or
// faults. The caller owns cleanup. No guest-provided virtual pointers are
// dereferenced by the kernel on any path, including malformed replies.
static int nativeResume(NativeTask *t,U budget) {
  if (!userReady() || !t->space || !budget || nativeActive || userSavedStack ||
      t->regs.ip-userVA(UV_CODE)>=t->bytes ||
      t->regs.sp<userVA(UV_STACK) || t->regs.sp>=userVA(UV_STACK+USER_STACK))
    return USER_DENIED;
  memcpy(t->space->root,kernelRoot,256*sizeof(L));
  nativeActive=&t->regs;
  userBudget=budget;
  int trap=userEnter((L)t->space->root,0,0,0);
  nativeActive=0;
  if (trap==NATIVE_CALL) ++t->calls;
  if (trap==NATIVE_QUANTUM) {
    ++t->preemptions;
    // The timer can interrupt immediately after the final RET, with the
    // stack already empty and the next IP at the read-only exit gate.
    if (t->regs.ip==userVA(UV_GATE) && t->regs.sp==userVA(UV_STACK+USER_STACK)) return 0;
  }
  return trap;
}

#define NATIVE_EMBED(name) \
  asm(".section .rdata,\"dr\"\n" \
      ".globl " #name "Program, " #name "End\n" \
      #name "Program:\n .incbin \"" #name ".apn\"\n " #name "End:\n .text"); \
  extern const B name##Program[],name##End[]
#define NATIVE_IMAGE(name) ((NativeImage){name##Program,(L)name##End-(L)name##Program})

#include "native_text.h"
