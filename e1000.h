// 82540EM, legacy descriptors, identity-mapped DMA and polling.
static inline U pciRead(U addr) {
  U v;
  asm volatile("outl %0,%%dx" ::"a"(addr), "d"(0xcf8));
  asm volatile("inl %%dx,%0" : "=a"(v) : "d"(0xcfc));
  return v;
}
typedef struct {
  L address;
  unsigned short length, check;
  B status, errors;
  unsigned short special;
} RxDesc;
typedef struct {
  L address;
  unsigned short length;
  B cso, cmd, status, css;
  unsigned short special;
} TxDesc;
enum { NRX = 64, NTX = 16 };
_Static_assert(sizeof(RxDesc) == 16 && sizeof(TxDesc) == 16,
               "legacy descriptors");
static volatile RxDesc rx[NRX] __attribute__((aligned(128)));
static volatile TxDesc tx[NTX] __attribute__((aligned(128)));
static B rxbuf[NRX][2048], txbuf[NTX][2048], mac[6];
static volatile U *nic;
static U rxhead, txtail, received, sent;
#define REG(offset) nic[(offset) / 4]
static int ethernetInit(void) {
  for (int i = 0; i < 32; i++) {
    U dev = 0x80000000u | (i << 11);
    if (pciRead(dev) != 0x100e8086)
      continue;
    U bar = pciRead(dev + 16);
    if (!bar || bar & 1)
      return 0;
    U cmd = pciRead(dev + 4);
    asm volatile("outw %%ax,%%dx" ::"a"(cmd | 6), "d"(0xcfc));
    nic = (volatile U *)(L)(bar & ~15u);
    break;
  }
  if (!nic)
    return 0;
  REG(0xd8) = ~0u;
  REG(0x100) = 0;
  REG(0x400) = 0;
  REG(0) = (REG(0) | 64) & ~(1u << 3);
  U lo = REG(0x5400), hi = REG(0x5404);
  for (int i = 0; i < 6; i++)
    mac[i] = (i < 4 ? lo : hi) >> (8 * (i % 4));
  REG(0x5404) = hi | 0x80000000u;
  for (int i = 0; i < NRX; i++)
    rx[i].address = (L)rxbuf[i];
  for (int i = 0; i < NTX; i++) {
    tx[i].address = (L)txbuf[i];
    tx[i].status = 1;
  }
  REG(0x2800) = (U)(L)rx;
  REG(0x2804) = (L)rx >> 32;
  REG(0x2808) = sizeof rx;
  REG(0x2810) = 0;
  REG(0x2818) = NRX - 1;
  REG(0x3800) = (U)(L)tx;
  REG(0x3804) = (L)tx >> 32;
  REG(0x3808) = sizeof tx;
  REG(0x3810) = 0;
  REG(0x3818) = 0;
  REG(0x410) = 10 | (8 << 10) | (6 << 20);
  REG(0x400) = 2 | 8 | (15 << 4) | (64 << 12);
  REG(0x100) = 2 | (1 << 15) | (1 << 26);
  return 1;
}
static B packet[1514];
static void transmit(int n) {
  if (n < 14 || n > 1514 || !(tx[txtail].status & 1))
    return;
  memcpy(txbuf[txtail], packet, n);
  tx[txtail].length = n;
  tx[txtail].cmd = 11;
  tx[txtail].status = 0;
  asm volatile("sfence" ::: "memory");
  txtail = (txtail + 1) % NTX;
  REG(0x3818) = txtail;
  sent++;
}
static void receiveFrame(B *, int);
static void pollEthernet(void) {
  for (int n = 0; n < NRX && (rx[rxhead].status & 1); n++) {
    asm volatile("lfence" ::: "memory");
    int len = rx[rxhead].length;
    if ((rx[rxhead].status & 2) && !(rx[rxhead].errors & 0x97) && len >= 14 &&
        len <= 2048) {
      received++;
      receiveFrame(rxbuf[rxhead], len);
    }
    rx[rxhead].status = 0;
    asm volatile("sfence" ::: "memory");
    REG(0x2818) = rxhead;
    rxhead = (rxhead + 1) % NRX;
  }
}
