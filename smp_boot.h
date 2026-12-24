// Allocate the real-mode SIPI page once, before the final EFI memory map.
// Allocation stays reserved as LoaderCode. If firmware cannot supply a
// suitable low page the scheduler simply uses the boot processor.
static L apLow;
static void apReserve(Fn *bs) {
  if (apLayout.count<2) return;
  L top=0x9ffff;
  if (!bs[5]((void *)1,1u,1ULL,&top) && top>=0x1000 && top<0xa0000 && !(top&4095))
    apLow=top;
}
