// ACPI fixed hardware on PC virtual machines. Read the simple _S5 package
// emitted by the VM firmware. This is not a general AML interpreter.
static U pmPort, sleepValue;
static U dword(B *p) {
  U v;
  memcpy(&v, p, 4);
  return v;
}
static L qword(B *p) {
  L v;
  memcpy(&v, p, 8);
  return v;
}
static int validTable(B *t) {
  if (!t)
    return 0;
  U n = dword(t + 4);
  if (n < 36 || n > 0x100000)
    return 0;
  B sum = 0;
  for (U i = 0; i < n; i++)
    sum += t[i];
  return !sum;
}
#ifdef APERTUM_SMP
#include "smp_madt.h"
static ApLayout apLayout;
#endif
static void readFixed(B *f) {
  if (!validTable(f) || dword(f + 4) < 90)
    return;
  U port = dword(f + 64);
  if (!port || port > 65535)
    return;
  B *d = (B *)(L)dword(f + 40);
  if (dword(f + 4) >= 148 && qword(f + 140))
    d = (B *)qword(f + 140);
  if (!validTable(d))
    return;
  for (U i = 37; i + 14 < dword(d + 4); i++) {
    if (dword(d + i) != 0x5f35535f || d[i + 4] != 0x12)
      continue;
    if (d[i - 1] != 8 && !(d[i - 1] == 92 && d[i - 2] == 8))
      continue;
    B *p = d + i + 5;
    p += 1 + (*p >> 6);
    if (*p++ < 1)
      continue;
    if (*p == 10)
      p++;
    if (*p > 7)
      continue;
    sleepValue = 0x2000 | (*p << 10);
    pmPort = port;
    return;
  }
}
static void powerInit(B *system) {
  B *cfg = (B *)qword(system + 112);
  for (L j = 0; j < qword(system + 104); j++, cfg += 24) {
    if (dword(cfg) != 0x8868e871 && dword(cfg) != 0xeb9d2d30)
      continue;
    B *r = (B *)qword(cfg + 16);
    if (!r || qword(r) != 0x2052545020445352ULL)
      continue;
    int wide = r[15] >= 2 && qword(r + 24);
    B *t = (B *)(wide ? qword(r + 24) : (L)dword(r + 16));
    if (!validTable(t))
      continue;
    U stride = wide ? 8 : 4;
    for (U i = 36; i + stride <= dword(t + 4); i += stride) {
      B *f = (B *)(wide ? qword(t + i) : (L)dword(t + i));
      if (f && dword(f) == 0x50434146)
        readFixed(f);
#ifdef APERTUM_SMP
      if (f && dword(f)==0x43495041 && !apLayout.count) apParse(f,&apLayout);
      if (apLayout.count && pmPort) return;
#else
      if (pmPort) return;
#endif
    }
  }
}
