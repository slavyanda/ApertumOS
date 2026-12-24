// AHCI 1.x. One command slot, one contiguous PRD, SATA disks only.
// Page 0 holds the list (0), receive FIS area (1024) and table (2048).
enum { AHCI_LIMIT = 8, AHCI_SECTORS = 256 };
typedef struct { volatile U *regs; B *area; } AhciPort;
static AhciPort ahciPorts[AHCI_LIMIT];
static U ahciCount;

static void ahciFis(B *fis, U command, L lba, U sectors) {
  fis[0] = 0x27;
  fis[1] = 0x80;
  fis[2] = command;
  fis[7] = command == 0xec ? 0 : 0x40;
  for (U i = 0; i < 3; i++) {
    fis[4+i] = lba >> (i*8);
    fis[8+i] = lba >> (24+i*8);
  }
  fis[12] = sectors;
  fis[13] = sectors >> 8;
}

static int ahciRun(AhciPort *a, U command, L lba, U count) {
  volatile U *p = a->regs;
  if ((p[10] & 15) != 3 || (p[12] & 0x4000000) || p[13] || p[14] ||
      !diskWait(p + 8, 0x88, 0)) return 0;
  U *list = (U *)a->area, *table = list + 512;
  memset(list, 0, 32);
  memset(table, 0, 144);
  list[0] = 5 | (command == 0x35 ? 64 : 0) | (count ? 1u << 16 : 0);
  list[2] = (U)(L)table;
  if (count) {
    table[32] = (U)(L)(a->area + PAGE_BYTES);
    table[35] = count * 512 - 1;
  }
  ahciFis((B *)table, command, lba, command == 0xec ? 0 : count);
  p[4] = ~0u;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  p[14] = 1;
  L start = ticks;
  for (U i = 0; i < 40000000 && ticks - start < 500; i++) {
    if (p[4] & 0x7d400000u) return 0;
    if (!(p[14] & 1)) {
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      return !(p[8] & 0xa9) && !(p[4] & 0x7d400000u) && list[1] == count * 512;
    }
    asm volatile("pause");
  }
  return 0;
}

static int ahciIO(void *context, U op, L lba, U count, B *data) {
  AhciPort *a = context;
  if (op == BLOCK_FLUSH) return ahciRun(a, 0xea, 0, 0);
  if ((op!=BLOCK_READ && op!=BLOCK_WRITE) || !data || !count || count>AHCI_SECTORS) return 0;
  B *bounce = a->area + PAGE_BYTES;
  if (op == BLOCK_WRITE) memcpy(bounce, data, count * 512);
  if (!ahciRun(a, op == BLOCK_WRITE ? 0x35 : 0x25, lba, count)) return 0;
  if (op == BLOCK_READ) memcpy(data, bounce, count * 512);
  return 1;
}

static L ahciIdentify(AhciPort *a,char *serial) {
  if (!ahciRun(a,0xec,0,1)) return 0;
  unsigned short *id=(unsigned short *)(a->area+PAGE_BYTES);
  if (!(id[83]&1024) || (id[106]&0xd000)==0x5000) return 0;
  for (U j=0;j<20;j++) {
    B c=((B *)id)[20+(j^1)];
    serial[j]=c>=32 && c<127 ? c : '?';
  }
  L sectors=qword((B *)(id+100));
  return sectors <= (1ULL<<48) ? sectors : 0;
}

static void ahciStart(U dev, L bar) {
  if (!mapDevice(bar, 0x1100)) return;
  volatile U *h = (volatile U *)bar;
  if (h[9] & 1) { // BOHC
    h[10] |= 2;
    if (!diskWait(h+10, 0x11, 0)) return;
  }
  diskBusMaster(dev);
  h[1] = 1u << 31;
  U ports = h[3];
  for (U i = 0; i < 32 && ahciCount < AHCI_LIMIT; i++) {
    if (!(ports & (1u << i))) continue;
    volatile U *p = h + 64 + 32*i;
    if ((p[10] & 15) != 3 || p[13] || p[14]) continue;
    // A USB boot may leave the port at the reset signature. The HBA
    // needs a receive buffer before it can accept the initial D2H FIS.
    U signature=p[9];
    if (signature!=0x101 && signature!=~0u) continue;
    p[5] = 0;
    p[6] &= ~1u;
    if (!diskWait(p+6, 1 << 15, 0)) continue;
    p[6] &= ~16u;
    if (!diskWait(p+6, 1 << 14, 0)) continue;
    B *area = newPages(1 + AHCI_SECTORS / 8, 1, DMA_TOP);
    if (!area) return;
    AhciPort *a = &ahciPorts[ahciCount++];
    *a = (AhciPort){p, area};
    p[0] = (U)(L)area;
    p[1] = 0;
    p[2] = (U)(L)(area + 1024);
    p[3] = 0;
    p[12] = ~0u;
    p[4] = ~0u;
    p[6] |= 16;
    // Never start command processing for ATAPI, a multiplier, an
    // unresponsive link, or a disk that disappeared during detection.
    if (!diskWait(p+8,0x88,0) || p[9]!=0x101 || (p[10]&15)!=3) {
      p[6] &= ~16u;
      continue;
    }
    p[6] |= 1;
    char serial[21]={0};
    L sectors=ahciIdentify(a,serial);
    if (!sectors) continue;
    Drive *d=driveAdd("AHCI",a,ahciIO,sectors,AHCI_SECTORS);
    if (d) memcpy(d->serial,serial,20);
  }
}
