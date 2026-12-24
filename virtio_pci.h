#ifndef APERTUM_VIRTIO_PCI_H
#define APERTUM_VIRTIO_PCI_H
// Modern VirtIO PCI capability discovery. The same byte layout serves
// input, storage, network and graphics. No legacy I/O port transport.
typedef unsigned short Vi16;
typedef struct { L addr; U len; Vi16 flags, next; } ViDescriptor;
typedef struct { U id, length; } ViUsed;
typedef struct {
  U deviceSelect, deviceFeatures, driverSelect, driverFeatures;
  Vi16 vector, queues;
  B status, generation;
  Vi16 select, size, irq, enable, offset;
  U desc[2], driver[2], device[2];
} ViCommon;
_Static_assert(sizeof(ViCommon)==56 && sizeof(ViDescriptor)==16 &&
               sizeof(ViUsed)==8, "virtio ABI");

typedef struct {
  volatile ViCommon *common;
  volatile B *config;
  volatile Vi16 *notify;
  U multiplier, notifyBytes, configBytes;
} ViPci;
static int viDiscover(U dev, ViPci *bus,U minimum) {
  *bus=(ViPci){0};
  L visited=0;
  U pos = pciRead(dev + 0x34) & 255;
  for (int i = 0; pos && i < 48; ++i) {
    if (pos < 0x40 || pos & 3 || (visited&(1ULL<<(pos/4)))) return 0;
    visited|=1ULL<<(pos/4);
    U cap = pciRead(dev + pos);
    U type = cap >> 24, size = (cap >> 16) & 255;
    if ((cap & 255) == 9 && (type == 1 || type == 2 || type == 4)) {
      if (size < (type == 2 ? 20 : 16) || pos + size > 256) return 0;
      U bar = pciRead(dev + pos + 4) & 255;
      if (bar > 5) return 0;
      U reg = dev + 16 + 4 * bar, low = pciRead(reg);
      if ((low & 3) || ((low & 4) && bar == 5)) return 0;
      L base = low & ~15u;
      if (low & 4) base |= (L)pciRead(reg + 4) << 32;
      U off = pciRead(dev + pos + 8), len = pciRead(dev + pos + 12);
      if (!base || base >= (1ULL << 47) || (off & 3) || !len ||
          base + off + len >= (1ULL << 47)) return 0;
      L addr = base + off;
#ifdef APERTUM_VM
      if (!mapDevice(addr, len)) return 0;
#endif
      if (type == 1) {
        if (bus->common || len<sizeof(ViCommon)) return 0;
        bus->common=(volatile ViCommon *)addr;
      }
      if (type == 4) {
        if (bus->config || len<minimum) return 0;
        bus->config=(volatile B *)addr;
        bus->configBytes=len;
      }
      if (type == 2) {
        if (bus->notify || len<2) return 0;
        bus->notify = (volatile Vi16 *)addr;
        bus->multiplier = pciRead(dev + pos + 16);
        bus->notifyBytes = len;
      }
    }
    pos = (cap >> 8) & 255;
  }
  return !pos && bus->common && bus->config && bus->notify;
}

static void viAddress(volatile U *reg, const volatile void *p) {
  reg[0] = (U)(L)p;
  reg[1] = (L)p >> 32;
}
#endif
