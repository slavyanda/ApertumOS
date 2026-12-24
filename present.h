// Dirty rectangles use half-open coordinates, as do the SVGA commands.
// Scan the two system RAM surfaces. Never read or combine writes to VRAM.
typedef struct { int left,top,right,bottom; } Damage;
static U nativeColor(U c) {
  return swapRGB ? ((c >> 16) | (c & 65280) | ((c & 255) << 16)) : c;
}
static inline int pixelsEqual(const U *a,const U *b) {
  L first[8],second[8],diff=0;
  __builtin_memcpy(first,a,sizeof first);
  __builtin_memcpy(second,b,sizeof second);
  for (int j=0;j<8;j++) diff|=first[j]^second[j];
  return diff==0;
}
static void presentRow(const U *row,U *last,volatile U *outRow,int y,
                       int left,int right,int valid,Damage *damage) {
  int first=right,after=left;
  for (int i=left;i<right;) {
    int end=right;
    if (right-i>=16) {
      end=i+16;
      if (valid && pixelsEqual(row+i,last+i)) {
        i=end;
        continue;
      }
    }
    for (;i<end;i++) {
      U c=row[i];
      if (valid && last[i]==c) continue;
      if (first>i) first=i;
      after=i+1;
      last[i]=c;
      outRow[i]=nativeColor(c);
    }
  }
  if (first>=after) return;
  if (damage->left>first) damage->left=first;
  if (damage->right<after) damage->right=after;
  if (damage->top>y) damage->top=y;
  if (damage->bottom<=y) damage->bottom=y+1;
}
