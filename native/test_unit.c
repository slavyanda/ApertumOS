// Negative test only. A supervisor must isolate every condition.
#include "unit.h"
__attribute__((section(".entry")))
void start(ApService *s) {
  serve(s,ASU_SUCCESS,0);
  if (!s->bytes) return;
  if (*s->data=='w') for (;;) asm volatile("pause");
  if (*s->data=='e') return;
  if (*s->data=='f') __builtin_trap();
  s->serial++;
  serve(s,ASU_SUCCESS,0);
}
