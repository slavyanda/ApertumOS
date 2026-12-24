// MADT topology for the boot processor and a bounded set of AP workers.
// The firmware table is parsed before the memory map handoff. No pointer
// to reclaimable ACPI data is kept by the scheduler.
enum { SMP_LIMIT=8 };
typedef struct {
  L lapic;
  U count, available, ids[SMP_LIMIT];
} ApLayout;
static int apParse(B *m,ApLayout *dest) {
  if (!m || dword(m)!=0x43495041u || !validTable(m) || dword(m+4)<44) return 0;
  U n=dword(m+4), hasOverride=0;
  ApLayout value={.lapic=dword(m+36)};
  for (U j=44;j<n;) {
    if (n-j<2 || m[j+1]<2 || m[j+1]>n-j) return 0;
    B *p=m+j;
    j+=p[1];
    if (p[0]==5) {
      if (p[1]<12 || hasOverride++) return 0;
      value.lapic=qword(p+4);
      continue;
    }
    if (p[0]!=0 && p[0]!=9) continue;
    if (p[1]<(p[0]?16:8)) return 0;
    U flags=dword(p+(p[0]?8:4));
    if (!(flags&1)) continue; // Ignore disabled or hot-plug-only CPUs.
    U id=p[0]?dword(p+4):p[3];
    if (id==~0u || (!p[0] && id==255)) return 0;
    for (U i=0;i<value.count;i++) if (value.ids[i]==id) return 0;
    value.available++;
    if (value.count<SMP_LIMIT) value.ids[value.count++]=id;
  }
  if (!value.lapic || value.lapic&4095 || value.lapic>>47 || !value.count) return 0;
  *dest=value;
  return 1;
}
