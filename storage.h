// QEMU q35 exposes the ICH9 AHCI function at 00:1f.2. Limit the preview
// to this controller, one direct SATA disk on port zero and 512-byte LBAs.
enum { ICH9 = 0x8000fa00u, AOS_BLOCKS = 524288, SATA_LIMIT = 268435456 };
static int ich9Present(void) {
  return pciRead(ICH9)==0x29228086 && (pciRead(ICH9+8)>>8)==0x010601;
}
enum { DISK_NONE, DISK_IDE, DISK_SATA };
static int diskPath(B *p,int partition) {
  int pci=-1;
  for (int n=0;p && n<16;n++) {
    U len=p[2]+256*p[3];
    if(len<4 || len>1024 || p[0]==127)return DISK_NONE;
    if(p[0]==1 && p[1]==1 && len==6) {
      if(pci>=0)return DISK_NONE; // no bridges
      pci=(p[5]<<3)|p[4];
    }
    if(p[0]==3) {
      int kind=DISK_NONE;
      if(pci==9 && p[1]==1 && len==8 && !dword(p+4))
        kind=DISK_IDE;
      if(pci==0xfa && p[1]==18 && len==10 && !p[4] && !p[5] &&
         ((p[6]==255 && p[7]==255) || (!p[6] && p[7]==128)) &&
         !p[8] && !p[9] && ich9Present())
        kind=DISK_SATA;
      B *tail=p+len;
      if(partition) {
        if(tail[0]!=4 || tail[1]!=1 || tail[2]!=42 || tail[3] ||
           dword(tail+4)!=1 || qword(tail+8)!=2048 || qword(tail+16)!=8192 ||
           tail[40]!=2 || tail[41]!=2) return DISK_NONE;
        tail+=42;
      }
      return (dword(tail)==0x0004ff7f) ? kind : DISK_NONE;
    }
    p+=len;
  }
  return DISK_NONE;
}
static U pathGuid[]={0x09576e91,0x11d26d3f,0xa000398e,0x3b7269c9};
static int bootTransport;
#ifdef APERTUM_DISK_MENU
static void identifyBootDisk(Fn *bs,void *image) {
  // EFI_LOADED_IMAGE_PROTOCOL.DeviceHandle points at the originating ESP.
  U guid[]={0x5b1b31a1,0x11d29562,0xa0003f8e,0x3b7269c9};
  B *loaded=0,*path=0;
  if(!bs[19](image,guid,&loaded) && loaded &&
     !bs[19](*(void**)(loaded+24),pathGuid,&path))
    bootTransport=diskPath(path,1);
}
#endif
