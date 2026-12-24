#ifndef APERTUM_USER_GATE
#define APERTUM_USER_GATE
// KPTI supervisor half. Each CPU supplies one private entry stack with its
// TSS/GDT, one descriptor-table page and one code page. The kernel identity
// map, kernel stacks, page allocator, other tasks and MMIO never enter it.
// No heap allocation, even during simultaneous AP initialization.
enum { GATE_LEAVES=5, GATE_TABLES=3*GATE_LEAVES };
typedef struct __attribute__((aligned(4096))) {
  L root[512],tables[GATE_TABLES][512];
  U used,leaves;
} GateTables;
static int gateAdd(GateTables *m,L page,L flags) {
  if (page<4096 || page>=(1ULL<<47) || (page&4095) || m->leaves>=GATE_LEAVES ||
      (flags&~((1ULL<<63)|2ULL))) return 0;
  L *table=m->root;
  for (int shift=39;shift>=21;shift-=9) {
    L *p=table+((page>>shift)&511);
    if (!*p) {
      if (m->used>=GATE_TABLES) return 0;
      *p=(L)m->tables[m->used++]|3;
    }
    table=(L *)(*p&~4095ULL);
  }
  L *p=table+((page>>12)&511);
  if (*p) return 0;
  *p=page|flags|1;
  ++m->leaves;
  return 1;
}
static int gateBuild(GateTables *m,L code,L idt,L cpu) {
  memset(m,0,sizeof *m);
  const L nx=1ULL<<63;
  if (!gateAdd(m,code,0) || !gateAdd(m,idt,nx)) return 0;
  for (U j=0;j<3;j++)
    if (!gateAdd(m,cpu+(L)j*4096,nx|2)) return 0;
  return m->leaves==GATE_LEAVES;
}
#endif
