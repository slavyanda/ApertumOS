// Test the actual page tables after hardware has set accessed / dirty flags.
static L testWalk(L *table,L va) {
  for (int shift=39;shift>=21;shift-=9) {
    L entry=table[(va>>shift)&511];
    if (!entry) return 0;
    CHECK((entry&0x87)==3); // no user permission or large pages
    table=(L *)(entry&0x000ffffffffff000ULL);
  }
  return table[(va>>12)&511]&~0x60ULL;
}
static void checkGate(UserCpu *cpu) {
  L code=(L)userEnter&~4095ULL;
  GateTables *m=&cpu->map;
  CHECK(m->leaves==5 && m->used && m->used<=GATE_TABLES);
  CHECK(testWalk(m->root,code)==(code|1));
  CHECK(testWalk(m->root,(L)gates)==((L)gates|nxBit|1));
  for (int j=0;j<3;j++) {
    L addr=(L)cpu+j*4096;
    CHECK(testWalk(m->root,addr)==(addr|nxBit|3));
  }
  CHECK(!testWalk(m->root,(L)cpu->map.root));
  CHECK(!testWalk(m->root,(L)&cpu->kernelFx));
  CHECK(!testWalk(m->root,(L)kernelRoot));
  CHECK(!testWalk(m->root,(L)&ticks));
  CHECK(!testWalk(m->root,(L)userImage));
  CHECK(!testWalk(m->root,(L)report));
  CHECK(!testWalk(m->root,stackBase+4096));
  CHECK(!testWalk(m->root,(L)video));
  CHECK(!testWalk(m->root,0));
  CHECK(!testWalk(m->root,userVA(UV_CODE)));
  CHECK(cpu->entryKernel==(L)kernelRoot && !cpu->savedStack && !cpu->active);
}
