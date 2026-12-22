// PC edition. File-level UEFI installation only. No raw block or NVRAM writes.
typedef unsigned short PcChar;
typedef struct { L revision; Fn open, close, del, read, write, getpos, setpos, info, setinfo, flush; } PcFile;
typedef struct { L revision; Fn root; } PcFS;
typedef struct { U rev; void *parent, *st, *device; } PcLoaded;
static U pcLoadedID[]={0x5b1b31a1,0x11d29562,0xa0003f8e,0x3b7269c9};
static U pcFsID[]={0x964e5b22,0x11d26459,0xa000398e,0x3b7269c9};
static U pcFsInfo[]={0x09576e93,0x11d26d3f,0xa000398e,0x3b7269c9};
static U pcFileInfo[]={0x09576e92,0x11d26d3f,0xa000398e,0x3b7269c9};
enum { pcSize = 195*1024*1024 };
#define PC_NEW 0x8000000000000003ULL
#define PC_MISSING 0x800000000000000eULL
static PcFile *pcData;
static void *pcDevice, *pcVolume;
static Fn *pcRT;
static char pcMarker[]="APERTUM-VOLUME43";
static PcFile *pcRoot(void *h){
 PcFS *s=0; PcFile *r=0;
 if(!h || services[19](h,pcFsID,&s) || !s || s->root(s,&r))return 0;
 return r;
}
static int pcIO(PcFile *f, void *p, L count, int wr){
 L got=count;
 if(!f || (wr?f->write:f->read)(f,&got,p) || got!=count)return 0;
 return 1;
}
static void pcClose(PcFile *f){if(f)f->close(f);}
static void pcClean(PcFile *f){if(f)f->del(f);}
static int pcReadWrite(L offset,void *data,L bytes,int wr){
 if(!pcData || offset>=pcSize || bytes>pcSize-offset || pcData->setpos(pcData,offset))return 0;
 if(!pcIO(pcData,data,bytes,wr))return 0;
 return !wr || !pcData->flush(pcData);
}
static int pcMount(void *dev){
 PcFile *r=pcRoot(dev);if(!r)return 0;
 L status=r->open(r,&pcData,L"\\EFI\\BOOT\\AFS3.DAT",3ULL,0ULL);
 pcClose(r);if(status || !pcData){pcData=0;return 0;}
 L info[128],sz=sizeof info; B buf[16];
 if(pcData->info(pcData,pcFileInfo,&sz,info)||sz<80||info[1]!=pcSize||
    !pcReadWrite(0,buf,16,0)||memcmp(buf,pcMarker,16)){
  pcClose(pcData);pcData=0;return 0;
 }
 pcVolume=dev;
 return 1;
}
typedef struct {L size; B readonly; B pad[7]; L total,free; U block; PcChar label[256];} PcInfo;
_Static_assert(__builtin_offsetof(PcInfo,label)==36,"EFI FS info");
#ifdef PC_SETUP
extern const B pcImage[];
static B pcZero[1024*1024],pcVerify[65536];
static void pcNumber(L a){
 PcChar buf[26],*s=buf+25;*s=0;
 do{*--s='0'+a%10;a/=10;}while(a);say16(s);
}
static int pcLabel(PcFile *r,PcInfo *v){
 L n=sizeof(*v); memset(v,0,sizeof(*v));
 if(!r || r->info(r,pcFsInfo,&n,v) || n<52 || v->readonly ||
    v->total<v->free ||
    memcmp(v->label,L"APERTUM",16))return 0;
 return 1;
}
static int pcEligible(PcFile *r,PcInfo *v){
 if(!pcLabel(r,v)||v->free<210ULL*1024*1024)return 0;
 PcFile *check=0;
 L status=r->open(r,&check,L"EFI",1ULL,0ULL);
 if(!status)pcClose(check);
 return status==PC_MISSING;
}
static void *pcFind(PcInfo *chosen,int existing){
 L n=0;void **handles=0,*found=0;
 if(!pcDevice || services[39]((void *)2,pcFsID,0,&n,&handles))return 0;
 for(L j=0;j<n;j++){
  if(handles[j]==pcDevice)continue;
  PcInfo v;PcFile *r=pcRoot(handles[j]);int eligible=existing?pcLabel(r,&v):pcEligible(r,&v);
  pcClose(r); if(!eligible)continue;
  if(found){found=0;break;}
  *chosen=v;found=handles[j];
 }
 services[9](handles);return found;
}
static PcFile *pcCreate(PcFile *r,PcChar *name,L attrs){
 PcFile *f=0;
 return r->open(r,&f,name,PC_NEW,attrs)?0:f;
}
static void pcInstall(void){
 PcInfo v,w;void *target=pcFind(&v,0);
 if(!target){
  SAY("\r\nNo unique eligible volume. Prepare a separate FAT32 EFI partition\r\n"
      "labelled APERTUM (512 MiB suggested), with no EFI folder.\r\n"
      "It must be visible to this firmware. No changes made.\r\n");return;
 }
 SAY("\r\nTarget: APERTUM    Volume: ");pcNumber(v.total>>20);SAY(" MiB    Free: ");pcNumber(v.free>>20);
 SAY(" MiB\r\nCreate EFI\\BOOT\\BOOTX64.EFI and a 195 MiB AFS3.DAT file.\r\n"
     "No formatting, partition changes or boot order changes.\r\n"
     "Type INSTALL in uppercase and press Enter. Any other key cancels.\r\n> ");
 for(char *s="INSTALL\r";*s;s++){
  if(key16()!=*s){SAY("\r\nCancelled. No files created.\r\n");return;}
  if(*s!=13){PcChar ch[2]={(PcChar)*s,0};say16(ch);}
 }
 SAY("\r\n");
 if(pcFind(&w,0)!=target || v.total!=w.total || v.free!=w.free){
  SAY("Target changed. Cancelled.\r\n");return;
 }
 PcFile *r=pcRoot(target),*efi=0,*dir=0,*dat=0,*exe=0;
 if(!pcEligible(r,&w) || w.total!=v.total || w.free!=v.free){pcClose(r);SAY("Target unavailable.\r\n");return;}
 efi=pcCreate(r,L"EFI",16ULL);if(!efi)goto bad;
 dir=pcCreate(efi,L"BOOT",16ULL);if(!dir)goto bad;
 SAY("Creating AFS3 storage. Please wait");
 dat=pcCreate(dir,L"AFS3.DAT",0ULL);if(!dat)goto bad;
 memcpy(pcZero,pcMarker,16);
 for(U i=0;i<195;i++){
  if(!pcIO(dat,pcZero,sizeof pcZero,1))goto bad;
  if(!i)memset(pcZero,0,16);
  if(i%20==0)SAY(".");
 }
 L meta[128],infoBytes=sizeof meta;
 if(dat->flush(dat)||dat->info(dat,pcFileInfo,&infoBytes,meta)||infoBytes<80||meta[1]!=pcSize||dat->setpos(dat,0ULL)||!pcIO(dat,pcVerify,16,0)||memcmp(pcVerify,pcMarker,16))goto bad;
 SAY("\r\nWriting and checking the EFI program...\r\n");
 exe=pcCreate(dir,L"BOOTX64.EFI",0ULL);if(!exe)goto bad;
 if(!pcIO(exe,(void*)pcImage,PC_BYTES,1)||exe->flush(exe)||exe->setpos(exe,0ULL))goto bad;
 for(U off=0;off<PC_BYTES;){
  U n=PC_BYTES-off;if(n>sizeof pcVerify)n=sizeof pcVerify;
  if(!pcIO(exe,pcVerify,n,0)||memcmp(pcVerify,pcImage+off,n))goto bad;
  off+=n;
 }
 pcClose(exe);pcClose(dat);pcClose(dir);pcClose(efi);pcClose(r);
 SAY("Installation verified. Power off with P, remove the USB drive,\r\n"
     "then use Boot from File on APERTUM: \\EFI\\BOOT\\BOOTX64.EFI.\r\nOr press B here to start using the installed data file.\r\n");
 return;
bad:
 pcClean(exe);pcClean(dat);pcClean(dir);pcClean(efi);pcClose(r);
 SAY("\r\nInstallation failed. Check APERTUM for partial files.\r\n");
}
static int pcMenu(void){
 for(;;){
  SAY("\r\n  ApertumOS Horizon  0.7.8   |   PC Preview   |   UEFI x64\r\n"
      "  --------------------------------------------------------\r\n"
      "  1    Live desktop (RAM only)\r\n"
      "  4    Live desktop, safe graphics (1024 x 768 preferred)\r\n"
      "  I    Install on a dedicated FAT32 volume labelled APERTUM\r\n"
      "  B    Start Horizon with the installed APERTUM data file\r\n"
      "  P    Power off      Q    Exit to firmware\r\n\r\n"
      "  Press one key: ");
  int k=key16();SAY("\r\n");
  if(k=='1'||k==13)return 1;
  if(k=='4'){requestedWidth=1024;safeBoot=1;return 1;}
  if(k=='Q'||k=='q'||!k)return 0;
  if(k=='P'||k=='p'){resetSystem(2,0,0,0);return 0;}
  if(k=='B'||k=='b'){
   PcInfo v;void *h=pcFind(&v,1);
   if(h&&pcMount(h))return 1;
   SAY("No unique writable APERTUM volume with valid AFS3.DAT.\r\n");
  }
  if(k=='I'||k=='i')pcInstall();
 }
}
#endif
