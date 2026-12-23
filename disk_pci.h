// Root PCI bus, memory BARs configured by the loader. No MSI/INTx required.
static int diskWait(volatile U *reg, U mask, U wanted) {
  L start = ticks;
  for (U i = 0; i < 40000000 && ticks - start < 500; ++i) {
    if ((*reg & mask) == wanted) return 1;
    asm volatile("pause");
  }
  return 0;
}
static void diskBusMaster(U dev) {
  U cmd = pciRead(dev + 4);
  asm volatile("outw %%ax,%%dx" :: "a"(cmd | 0x406), "d"(0xcfc) : "memory");
}
#include "ahci.h"
#include "nvme.h"

static void storagePCI(void) {
  for (U slot = 0; slot < 32; ++slot) {
    U base = 0x80000000u | (slot << 11);
    if ((pciRead(base) & 65535) == 65535) continue;
    U functions = pciRead(base + 12) & 0x800000 ? 8 : 1;
    for (U fn = 0; fn < functions; ++fn) {
      U dev = base | fn << 8, cls = pciRead(dev + 8) >> 8;
      if ((cls != 0x010601 && cls != 0x010802) || !(pciRead(dev + 4) & 2)) continue;
      U low = pciRead(dev + (cls == 0x010601 ? 36 : 16));
      if ((low & 3) || low == 0 || low == ~0u) continue;
      L bar = low & ~15u;
      if (cls == 0x010601) {
        if (!(low & 4)) ahciStart(dev, bar);
      } else {
        if (low & 4) bar |= (L)pciRead(dev+20) << 32;
        nvmeStart(dev, bar);
      }
    }
  }
}
