// The search daemon never calls APC1. Each int 81h hands exactly one
// transaction back to the kernel and parks the process until the next one.
#include "search_match.h"

__attribute__((section(".entry")))
void start(ApdQuery *q,void *unused,const unsigned char *input) {
  (void)unused;
  while (searchReply(q,input))
    asm volatile("int $0x81" ::: "memory","cc");
}
