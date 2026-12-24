// QEMU fixture only. Probe the documented APX1 rights with well-formed
// requests, then exercise containment of a process-local fault
// and of a loop without system calls.
#include "app.h"
__attribute__((section(".entry")))
void start(ApCall *q,ApView *v) {
  if (call(q,AP_DESCRIBE,0,0,0)!=AP_OK || q->bytes!=sizeof(ApIdentity)) return;
  const ApIdentity *identity=(const ApIdentity *)q->data;
  ApWord pid=identity->pid;
  if (!pid || identity->caps!=(AP_RIGHT_OUTPUT|AP_RIGHT_KEYS|AP_RIGHT_INFO)) return;
  if (call(q,AP_OPEN,0,0,0)!=AP_DENIED ||
      call(q,AP_READ,0,1,0)!=AP_DENIED ||
      call(q,AP_APPEND,0,1,0)!=AP_DENIED ||
      call(q,AP_CLOSE,0,1,0)!=AP_DENIED ||
      call(q,AP_SURFACE_CREATE,0,0,0)!=AP_DENIED ||
      call(q,AP_BLIT,0,0,0)!=AP_DENIED ||
      call(q,AP_STATE_LOAD,0,0,0)!=AP_DENIED ||
      call(q,AP_STATE_SAVE,0,0,0)!=AP_DENIED ||
      call(q,AP_FIND,0,0,0)!=AP_DENIED ||
      call(q,AP_TOP,0,0,0)!=AP_DENIED ||
      call(q,AP_SEND,0,pid,42)!=AP_DENIED ||
      call(q,AP_RECEIVE,0,0,0)!=AP_DENIED) return;
  zero(v,sizeof *v);
  ApRow *r=line(v,0,AP_COLOR_TEXT);
  add(r,"Restricted PID "); number(r,pid);
  add(line(v,1,AP_COLOR_TEXT),"No file, process table or IPC access");
  show(q,v);
  for (;;) {
    ApWord key=waitFor(q,0);
    if (key=='b') for (;;) asm volatile("pause");
    if (key=='x') __builtin_trap();
    if (key=='q') return;
  }
}
