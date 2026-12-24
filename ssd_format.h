#include "native_version.h"
#include "apu_layout.h"
// Bare-metal formatter for a checked or explicitly reformatted device. Write the
// bootloader and data volume first. Publish partition tables only at the end.
extern const B payload[];
enum { SSD_FAT=APU_FAT, SSD_DATA=APU_DATA, SSD_CODE=(SSD_BYTES+511)/512 };
_Static_assert(SSD_CODE+5 <= APU_CLUSTERS, "EFI loader fits before update banks");
static void ssd32(B *p,U x) { memcpy(p,&x,4); }
static void ssd64(B *p,L x) { memcpy(p,&x,8); }
static int ssdWrite(Drive *d,L at,U n,void *data) {
  static B check[65536];
  B *p=data;
  if (!blockIO(d,at,n,data,1)) return 0;
  while (n) {
    U count=n>128 ? 128 : n;
    if (!blockIO(d,at,count,check,0) || memcmp(check,p,count*512)) return 0;
    n-=count;
    at+=count;
    p+=count*512;
  }
  return 1;
}

// Local identifiers for disk and partition labels, not secret values.
static void ssdGuid(B *dst, L seed) {
  for (int i=0;i<16;i++) {
    seed ^= seed<<13;
    seed ^= seed>>7;
    seed ^= seed<<17;
    dst[i]=seed>>24;
  }
  dst[7]=(dst[7]&15)|64;
  dst[8]=(dst[8]&63)|128;
}
static void ssdEntry(B *p,char *name,U cluster,U size) {
  memcpy(p,name,11);
  p[11]=size ? 32 : 16;
  p[16]=p[18]=p[24]=33;
  p[26]=cluster; p[27]=cluster>>8;
  ssd32(p+28,size);
}
static int ssdEsp(Drive *d,U serial) {
  // Installer runs only on the boot processor. Leave the kernel stack free
  // for nested controller operations and reset scratch space on every retry.
  static B boot[512],info[512],dirs[1536];
  static U fat[SSD_FAT*128];
  memset(boot,0,sizeof boot);
  memset(info,0,sizeof info);
  memset(dirs,0,sizeof dirs);
  memset(fat,0,sizeof fat);
  boot[0]=0xeb; boot[1]=0x58; boot[2]=0x90;
  memcpy(boot+3,"APERTUM ",8);
  boot[12]=2; boot[13]=1; boot[14]=32; boot[16]=2;
  boot[21]=248; boot[24]=63; boot[26]=255;
  ssd32(boot+28,ESP_START);
  ssd32(boot+32,ESP_SIZE);
  ssd32(boot+36,SSD_FAT);
  boot[44]=2; boot[48]=1; boot[50]=6;
  boot[64]=128; boot[66]=41;
  ssd32(boot+67,serial);
  memcpy(boot+71,"APERTUM    FAT32   ",19);
  boot[90]=0xeb; boot[91]=0xfe; boot[510]=85; boot[511]=170;
  ssd32(info,0x41615252);
  ssd32(info+484,0x61417272);
  ssd32(info+488,ESP_SIZE-SSD_DATA-3-SSD_CODE-APU_RESERVE);
  ssd32(info+492,5+SSD_CODE);
  ssd32(info+508,0xaa550000);
  fat[0]=0xffffff8;
  fat[1]=fat[2]=fat[3]=fat[4]=0xfffffff;
  for (U i=0;i<SSD_CODE;i++) fat[5+i]=i+1==SSD_CODE ? 0xfffffff : 6+i;
  memcpy(dirs,"APERTUM    ",11);
  dirs[11]=8;
  ssdEntry(dirs+32,"EFI        ",3,0);
  ssdEntry(dirs+512,".          ",3,0);
  ssdEntry(dirs+544,"..         ",0,0);
  ssdEntry(dirs+576,"BOOT       ",4,0);
  ssdEntry(dirs+1024,".          ",4,0);
  ssdEntry(dirs+1056,"..         ",3,0);
  ssdEntry(dirs+1088,"BOOTX64 EFI",5,SSD_BYTES);
  // Reserve two independent banks and journal sectors. Future updates never
  // have to allocate FAT chains or edit a directory entry on the boot path.
  for (U j=0;j<4;j++) {
    U first=apuCluster(j),count=j<2?APU_CLUSTERS:1;
    B *entry=dirs+1120+j*32;
    ssdEntry(entry,(char *)apuNames[j],first,count*512);
    entry[11]=7; // read-only, hidden, system
    for (U k=0;k<count;k++) fat[first+k]=k+1==count?0xfffffff:first+k+1;
  }
  ApuJournal init={.magic=APU_MAGIC,.serial=serial};
  for (U j=0;j<2;j++) {
    init.generation=j+1;
    init.crc=checksum(&init,508);
    if (!ssdWrite(d,ESP_START+APU_STATE+64*j,1,&init)) return 0;
  }
  static B code[SSD_CODE*512];
  memcpy(code,payload,SSD_BYTES);
  return ssdWrite(d,ESP_START+SSD_DATA+3,SSD_CODE,code) &&
         ssdWrite(d,ESP_START+SSD_DATA,3,dirs) &&
         ssdWrite(d,ESP_START+32,SSD_FAT,fat) &&
         ssdWrite(d,ESP_START+32+SSD_FAT,SSD_FAT,fat) &&
         ssdWrite(d,ESP_START+7,1,info) && ssdWrite(d,ESP_START+6,1,boot) &&
         ssdWrite(d,ESP_START+1,1,info) && ssdWrite(d,ESP_START,1,boot);
}

static int ssdData(Drive *d,B *guid) {
  static Index initial;
  static A4Range map[COUNT];
  B welcome[512]="ApertumOS Native " NATIVE_VERSION " / AFS4\n\nF2  Files     F3  Editor     F4  Terminal\n"
    "F5  Settings  Alt+Shift  RU / EN   F10 Lock\n\n"
    "Use volume to see disk space. Use usb ls to browse a FAT32 drive.";
  A4Super super={"APERTUM-VOLUME44",A4_BASE,d->sectors-33,4,512,A4_META,
                 A4_STRIDE,A4_POOL,COUNT,{0},{0},0};
  memcpy(super.disk,guid,16);
  super.crc=checksum(&super,508);
  U n=length((char *)welcome);
  initial.magic=A4_MAGIC;
  initial.speed=1;
  initial.node[0]=(Node){"welcome.txt",ROOT,TXT,n,0,checksum(welcome,n),0};
  initial.node[1]=(Node){"Документы",ROOT,DIR,0,0,0,0};
  initial.node[2]=(Node){"Изображения",ROOT,DIR,0,0,0,0};
  initial.node[3]=(Node){"Проекты",ROOT,DIR,0,0,0,0};
  initial.node[INBOX]=(Node){"inbox",ROOT,DIR,0,0,0,0};
  initial.node[APPS]=(Node){"apps",ROOT,DIR,0,0,0,0};
  map[0]=(A4Range){a4Top(d->sectors)-A4_PAGE,n};
  if (!a4Valid(initial.node,map,d->sectors) || !ssdWrite(d,map[0].first,1,welcome)) return 0;
  for (int i=0;i<2;i++) {
    L at=A4_BASE+A4_META+i*A4_STRIDE;
    initial.gen=i+1;
    initial.crc=crcMore(indexCrc(&initial),map,sizeof map);
    if (!ssdWrite(d,at+A4_MAP,A4_MAP_SECTORS,map) ||
        !ssdWrite(d,at,A4_MAP,&initial)) return 0;
  }
  return ssdWrite(d,A4_BASE,1,&super);
}
static void ssdPart(B *entry,const B *kind,L seed,L first,L last,char *name) {
  memcpy(entry,kind,16);
  ssdGuid(entry+16,seed);
  ssd64(entry+32,first);
  ssd64(entry+40,last);
  for (U i=0;name[i];i++) entry[56+i*2]=name[i];
}
// Quick format clears the boot and reserved areas including both inboxes.
// The file pool remains unallocated. This is not a secure erase.
static int ssdClearLayout(Drive *d) {
  static B zeros[1024*512];
  if (d->sectors<SSD_MIN || d->sectors>(1ULL<<48)) return 0;
  if (!ssdWrite(d,d->sectors-33,33,zeros)) return 0;
  for (U at=0;at<A4_START;at+=1024) {
    U count=A4_START-at<1024 ? A4_START-at : 1024;
    if (!ssdWrite(d,at,count,zeros)) return 0;
  }
  return 1;
}
static int ssdFormat(Drive *d,L seed) {
  if (d->sectors<SSD_MIN || d->sectors>(1ULL<<48)) return 0;
  B mbr[512]={0}, h[512]={0};
  static B table[16384];
  L last=d->sectors-1;
  seed|=1;
  ssdGuid(h+56,seed);
  ssdPart(table,espKind,seed+2,ESP_START,A4_BASE-1,"EFI System");
  ssdPart(table+128,dataKind,seed+4,A4_BASE,last-33,"Apertum Data");
  if (!ssdEsp(d,dword(h+56)) || !ssdData(d,h+56)) return 0;
  memcpy(h,"EFI PART",8);
  ssd32(h+8,65536); ssd32(h+12,92);
  ssd64(h+40,34); ssd64(h+48,last-33);
  ssd32(h+80,128); ssd32(h+84,128);
  ssd32(h+88,checksum(table,sizeof table));
  for (int backup=1;backup>=0;--backup) {
    L at=backup ? last : 1, start=backup ? last-32 : 2;
    ssd64(h+24,at); ssd64(h+32,backup ? 1 : last); ssd64(h+72,start);
    ssd32(h+16,0);
    ssd32(h+16,checksum(h,92));
    if (!ssdWrite(d,start,32,table) || !ssdWrite(d,at,1,h)) return 0;
  }
  mbr[448]=2; mbr[450]=238;
  mbr[451]=mbr[452]=mbr[453]=255;
  ssd32(mbr+454,1); ssd32(mbr+458,a4Size(last));
  mbr[510]=85; mbr[511]=170;
  return ssdWrite(d,0,1,mbr);
}
