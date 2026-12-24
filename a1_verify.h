// Common ABI validator for standalone and signed packages.
static int printable(char *s, int cap) {
  for (int i = 0; i < cap; i++) {
    if (!s[i])
      return i > 0;
    if (s[i] < 32 || s[i] > 126)
      return 0;
  }
  return 0;
}
static int packageMetadata(Package *p,U size) {
  U crc = p->crc;
  p->crc = 0;
  U expected = checksum(p, size);
  p->crc = crc;
  if (crc != expected || !printable(p->id, 24) || !printable(p->name, 24) ||
      !printable(p->author, 24) || !printable(p->version, 16) ||
      !printable(p->description, 72))
    return 0;
  for (char *s = p->id; *s; s++)
    if (!((*s >= 'a' && *s <= 'z') ||
          (s > p->id && ((*s >= '0' && *s <= '9') || *s == '_' || *s == '-'))))
      return 0;
  return 1;
}
static int verified(Package *p, U size) {
  if (size < 264 || size > 32768 || p->magic != 0x314b5041 || p->size != size ||
      p->arch != 1 || ((p->minOS > 50 || p->rights != 1) && !a1HasIPC(p)) ||
      p->deps || !p->count ||
      p->count > 2048 || 256 + p->count * 8 > size)
    return 0;
  if (!packageMetadata(p,size)) return 0;
  Ins *code = (Ins *)(p + 1);
  for (U j = 0; j < p->count; j++)
    if (!a1ValidIns(p, code[j])) return 0;
  return 1;
}
