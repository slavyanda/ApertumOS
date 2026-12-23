#include "layout4.h"

static int volumeHeader(B *h, int backup, L sectors) {
  if (sectors < SSD_MIN || !same(h, "EFI PART", 8) || dword(h+8) != 65536 ||
      dword(h+12) != 92 || qword(h+24) != (backup ? sectors-1 : 1) ||
      qword(h+32) != (backup ? 1 : sectors-1) ||
      qword(h+40) != 34 || qword(h+48) != sectors-34 ||
      qword(h+72) != (backup ? sectors-33 : 2) ||
      dword(h+80) != 128 || dword(h+84) != 128) return 0;
  U crc = dword(h+16);
  memset(h+16, 0, 4);
  return checksum(h, 92) == crc;
}

static int apertureVolume(Drive *d) {
  static B entries[16384], mirror[16384];
  B h[512], b[512];
  d->afs4=0;
  if (d->sectors < SSD_MIN || !blockIO(d, 1, 1, h, 0)) return 0;
  L sectors = qword(h+32)+1;
  if ((sectors != d->sectors && sectors != SECTORS) || sectors > d->sectors ||
      !volumeHeader(h, 0, sectors) || !blockIO(d, sectors-1, 1, b, 0) ||
      !volumeHeader(b, 1, sectors) || !same(h+56, b+56, 16) ||
      dword(h+88) != dword(b+88) ||
      !blockIO(d, 2, 32, entries, 0) || checksum(entries, sizeof entries) != dword(h+88) ||
      !blockIO(d, sectors-33, 32, mirror, 0) || !same(entries, mirror, sizeof entries))
    return 0;
  if (!same(entries, espKind, 16) || qword(entries+32) != ESP_START || qword(entries+48) ||
      !same(entries+128, dataKind, 16) || qword(entries+168) != sectors-34 ||
      qword(entries+176)) return 0;
  for (U i=256; i<sizeof entries; ++i) if (entries[i]) return 0;
  if (sectors == SECTORS && qword(entries+40)==10239 && qword(entries+160)==BASE)
    return blockIO(d, BASE, 1, b, 0) && same(b, "APERTUM-VOLUME43", 16);
  A4Super s;
  if (d->sectors != sectors || qword(entries+40)!=A4_BASE-1 ||
      qword(entries+160)!=A4_BASE || !blockIO(d,A4_BASE,1,&s,0) ||
      !validSuper(&s,sectors,h+56)) return 0;
  d->afs4 = 1;
  return 1;
}

static int chooseVolume(void) {
  if (systemDrive) return !systemDrive->failed;
  Drive *found = 0;
  if (driveOverflow) return 0;
  for (int i=0; i<DRIVE_LIMIT; ++i) {
    Drive *d = drives+i;
    if (!d->request || !apertureVolume(d)) continue;
    if (found) {
      ambiguousVolume = 1;
      return 0;
    }
    found = d;
  }
  systemDrive = found;
  return found != 0;
}
