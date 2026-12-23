// Fixed 256 MiB Apertum image. A physical medium can be larger. No writes
// to partition tables, the ESP, the host staging area or unused tail sectors.
static int volumeHeader(B *h, int backup) {
  if (!same(h, "EFI PART", 8) || dword(h+8) != 65536 || dword(h+12) != 92 ||
      qword(h+24) != (backup ? SECTORS-1 : 1) ||
      qword(h+32) != (backup ? 1 : SECTORS-1) ||
      qword(h+40) != 34 || qword(h+48) != SECTORS-34 ||
      qword(h+72) != (backup ? SECTORS-33 : 2) ||
      dword(h+80) != 128 || dword(h+84) != 128) return 0;
  U crc = dword(h+16);
  memset(h+16, 0, 4);
  return checksum(h, 92) == crc;
}

static int apertureVolume(Drive *d) {
  static const B kind[] = {0xdb,0x21,0xa8,0x55,0x6b,0,0x16,0x4e,
                           0xa4,0xcc,0x14,0x09,0x43,0xe4,0x12,0x34};
  static const B esp[] = {0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,
                          0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b};
  static B entries[16384], mirror[16384];
  B h[512], b[512];
  if (d->sectors < SECTORS || !blockIO(d, 1, 1, h, 0) || !volumeHeader(h, 0) ||
      !blockIO(d, SECTORS-1, 1, b, 0) || !volumeHeader(b, 1) ||
      !same(h+56, b+56, 16) || dword(h+88) != dword(b+88) ||
      !blockIO(d, 2, 32, entries, 0) || checksum(entries, sizeof entries) != dword(h+88) ||
      !blockIO(d, SECTORS-33, 32, mirror, 0) || !same(entries, mirror, sizeof entries))
    return 0;
  if (!same(entries, esp, 16) || qword(entries+32) != 2048 || qword(entries+40) != 10239 ||
      !same(entries+128, kind, 16) || qword(entries+160) != BASE ||
      qword(entries+168) != SECTORS-34 || qword(entries+176)) return 0;
  for (U i=256; i<sizeof entries; ++i) if (entries[i]) return 0;
  return blockIO(d, BASE, 1, b, 0) && same(b, "APERTUM-VOLUME43", 16);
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
