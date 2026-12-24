// The only executable code mapped for A1, apart from the return stub.
// Called with the Microsoft x64 ABI at CPL3. No calls into the kernel.
#if defined(__SSE__) || defined(__SSE2__) || defined(__MMX__)
#error SIMD must be disabled in the A1 interpreter
#endif
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "a1_engine.h"

__attribute__((ms_abi, section(".text")))
void a1_entry(A1Exchange *q, U *memory, const Package *pkg) {
  a1Step(q, memory, pkg);
}
