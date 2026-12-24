#include "decimal.h"
__attribute__((section(".entry")))
void start(CalcFrame *frame,Decimal *s) {
  decimalClear(s);
  for (;;) {
    decimalStep(s,frame);
    asm volatile("int $0x81" ::: "memory","cc");
  }
}
