#ifndef APERTUM_KERNEL_IMAGE
#define APERTUM_KERNEL_IMAGE
// Relocations have already been applied by the firmware. After handoff use
// the PE section table to remove execute access from data and write access
// from code. This parser is only for our own already-loaded kernel image.
static U imageWord(const B *src) {
  return src[0]|((U)src[1]<<8);
}
static U imageLong(const B *src) {
  return imageWord(src)|(imageWord(src+2)<<16);
}
typedef int (*ImageProtect)(void *,U,U,int,int);
static int imagePermissions(const B *base,ImageProtect set,void *context) {
  if (imageWord(base)!=0x5a4d) return 0;
  U pe=imageLong(base+60);
  if (pe<64 || pe>4096-264 || imageLong(base+pe)!=0x4550 ||
      imageWord(base+pe+4)!=0x8664 || imageWord(base+pe+24)!=0x20b) return 0;
  U sections=imageWord(base+pe+6),optional=imageWord(base+pe+20);
  U start=pe+24+optional,bytes=imageLong(base+pe+80);
  if (!sections || sections>32 || optional<112 || start+sections*40>4096 ||
      imageLong(base+pe+56)!=4096 || bytes<8192 || (bytes&4095) ||
      bytes>(1u<<30) || imageLong(base+pe+84)>4096) return 0;
  // Validate every bound before changing the first mapping.
  U executable=0,previous=4096;
  for (U j=0;j<sections;j++) {
    const B *sec=base+start+j*40;
    U size=imageLong(sec+8),offset=imageLong(sec+12),flags=imageLong(sec+36);
    if (!size || offset<previous || offset>=bytes || size>bytes-offset || (offset&4095) ||
        (flags&0xa0000000u)==0xa0000000u) return 0;
    previous=offset+size;
    if (flags&(1u<<29)) executable++;
  }
  if (!executable || !set(context,0,4096,0,0)) return 0;
  for (U j=0;j<sections;j++) {
    const B *sec=base+start+j*40;
    U size=imageLong(sec+8),offset=imageLong(sec+12),flags=imageLong(sec+36);
    if (!set(context,offset,size,!!(flags&(1u<<31)),!!(flags&(1u<<29)))) return 0;
  }
  return 1;
}
#endif
