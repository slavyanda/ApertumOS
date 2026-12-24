// Accept printable ASCII and the Cyrillic glyphs the shell actually renders.
// Reject malformed pairs, controls, interior NUL and truncated input. Returned
// data must have an explicit length; this never walks a guest-owned C string.
static int nativeText(const B *text,U n,int lines) {
  for (U i=0;i<n;++i) {
    U c=text[i];
    if ((c>=32 && c<127) || (lines && c=='\n')) continue;
    if ((c!=208 && c!=209) || ++i>=n) return 0;
    U d=text[i];
    if (c==208 ? !(d==129 || (d>=144 && d<=191)) :
                 !(d==145 || (d>=128 && d<=143))) return 0;
  }
  return 1;
}
