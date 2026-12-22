// The installer runs before ExitBootServices. Only firmware Block I/O here.
// The installed kernel switches to its own AHCI/ATA driver.
typedef struct {U id; B removable,present,logical,ro,cache; U size,align; L last;} Media;
typedef struct {L revision; Media *media; Fn reset,read,write,flush;} Block;
typedef struct {Block *b; U id,blocks; int kind;} Destination;
static int target(Destination *dest) {
  U id[]={0x964e5b21,0x11d26459,0xa000398e,0x3b7269c9};
  void **handles=0; L count=0; U fixed=0;
  *dest=(Destination){0};
  if(services[39]((void*)2,id,0,&count,&handles))return 0;
  for(L j=0;j<count;j++){
    Block *b=0; B *p=0;
    if(services[19](handles[j],id,&b)||!b||!b->media){fixed=2;break;}
    Media *m=b->media;
    if(!m->present||m->logical||m->removable)continue;
    ++fixed;
    if(m->ro||m->size!=512||m->align>4096||(m->align&(m->align-1))||
       !b->read||!b->write||!b->flush||m->last<AOS_BLOCKS-1||m->last>=SATA_LIMIT)continue;
    if(services[19](handles[j],pathGuid,&p)||!p)continue;
    int kind=diskPath(p,0);
    if(!kind || (kind==DISK_IDE && m->last!=AOS_BLOCKS-1))continue;
    *dest=(Destination){b,m->id,(U)(m->last+1),kind};
  }
  services[9](handles);
  return fixed==1 && dest->b;
}
static void number16(U x){
  unsigned short s[12]={0};
  int i=11;
  do{s[--i]='0'+x%10;x/=10;}while(x);
  say16(s+i);
}
enum { SCAN_BYTES=4*1024*1024, CHUNK_BYTES=65536 };
static B io[SCAN_BYTES] __attribute__((aligned(4096)));
static B patch[CHUNK_BYTES] __attribute__((aligned(4096)));
extern const B payload[];
// Reduce the entire buffer, including the last sector. No sampling.
static int nonzero(U bytes){
  typedef L Pair __attribute__((vector_size(16),may_alias));
  const Pair *v=(const Pair*)io;
  Pair a={0,0},b=a,c=a,d=a;
  for(U i=0;i<bytes/16;i+=4){
    a|=v[i];b|=v[i+1];c|=v[i+2];d|=v[i+3];
  }
  a|=b|c|d;
  return !!(a[0]|a[1]);
}
static int checkBlank(Destination d){
  U step=d.kind==DISK_SATA ? SCAN_BYTES/512 : 128;
  U shown=0;
  for(U l=0;l<d.blocks;){
    U n=d.blocks-l<step ? d.blocks-l : step;
    if(d.b->read(d.b,d.id,(L)l,(L)n*512,io)){
      SAY("Read error. No writes.\r\n");return 0;
    }
    if(nonzero(n*512)){
      SAY("Disk is not empty. Installation blocked. No writes.\r\n");return 0;
    }
    l+=n;
    if(l/2048!=shown && (!(l%2048) || l==d.blocks)){
      shown=l/2048;
      if((shown%64)==0 || l==d.blocks){
        SAY("\rChecked ");number16(shown);SAY(" / ");number16(d.blocks/2048);SAY(" MiB   ");
      }
      unsigned short k[2]={0};
      if(!keys[1](keys,k) && (k[0]==23||k[1]==27)){
        SAY("\r\nCancelled. No writes.\r\n");return 0;
      }
    }
  }
  SAY("\r\n");return 1;
}
static void gpt32(B *p,U x){memcpy(p,&x,4);}
static void gpt64(B *p,L x){memcpy(p,&x,8);}
static void adjustHeader(B *h,U blocks,int backup){
  gpt64(h+24,backup?blocks-1:1);
  gpt64(h+32,backup?1:blocks-1);
  gpt64(h+48,blocks-34);
  gpt64(h+72,backup?blocks-33:2);
  gpt32(h+16,0);gpt32(h+16,checksum(h,92));
}
// OVMF may connect just the selected CD-ROM on a multiport controller.
// Ask its existing driver to enumerate the other children before targeting.
static void connectDisks(void){
  U pciIo[]={0x4cf5b200,0x4ca568b8,0x3eb2ec9e,0x9a02503f};
  void **h=0; L count=0;
  if(services[39]((void*)2,pciIo,0,&count,&h))return;
  for(L i=0;i<count;i++){
    B *p=0;
    if(services[19](h[i],pathGuid,&p) || !p)continue;
    for(int j=0;j<16 && p[0]!=127;j++){
      U n=p[2]+256*p[3]; if(n<4||n>1024)break;
      if(p[0]==1 && p[1]==1 && n==6 && dword(p+6)==0x0004ff7f &&
         ((p[4]==2 && p[5]==31)||(p[4]==1 && p[5]==1)))
        services[33](h[i],(void*)0,(void*)0,1);
      p+=n;
    }
  }
  services[9](h);
}
static int installDisk(void){
  connectDisks();
  Destination d,again;
  if(!target(&d)){
    SAY("No eligible disk. Attach only one blank disk.\r\n");
    SAY("q35 SATA0 (256 MiB - 128 GiB) or i440fx IDE0 master (256 MiB).\r\n");
    return 0;
  }
  SAY("Target: ");say16(d.kind==DISK_SATA?L"SATA0 / ICH9 AHCI":L"IDE0 primary master");
  SAY("   ");number16(d.blocks);SAY(" sectors of 512 bytes.\r\n");
  SAY("Checking every sector. Esc cancels.\r\n");
  if(!checkBlank(d))return 0;
  SAY("Blank disk. Create GPT, EFI and Apertum AFS3?\r\n");
  if(d.blocks>AOS_BLOCKS)SAY("256 MiB system layout. Extra space stays unallocated.\r\n");
  SAY("Type INSTALL in uppercase and press Enter. Any other input cancels.\r\n");
  for(char *s="INSTALL\r";*s;s++)if(key16()!=*s){
    SAY("Cancelled. No writes.\r\n");return 0;
  }
  if(!target(&again)||d.b!=again.b||d.id!=again.id||d.blocks!=again.blocks||d.kind!=again.kind){
    SAY("Media changed. Cancelled. No writes.\r\n");return 0;
  }
  // The backup array and header occupy exactly the last 33 sectors.
  // Leave the remaining space free, keep the AFS3 partition and its bounds.
  // Commit the primary header last. Check every overwritten sector again.
  for(int j=CHUNKS-1;j>=0;j--){
    const B *src=payload+j*(CHUNK_BYTES+4);
    U l=dword((B*)src),bytes=CHUNK_BYTES;
    if(l>AOS_BLOCKS-128 || l%128)goto fail;
    memcpy(patch,src+4,bytes);
    if(l==AOS_BLOCKS-128){
      bytes=33*512;
      memmove(patch,patch+CHUNK_BYTES-bytes,bytes);
      l=d.blocks-33;
      adjustHeader(patch+32*512,d.blocks,1);
    }else if(!l){
      gpt32(patch+458,d.blocks-1);
      adjustHeader(patch+512,d.blocks,0);
    }
    if(d.b->read(d.b,d.id,(L)l,(L)bytes,io)||nonzero(bytes)||
       d.b->write(d.b,d.id,(L)l,(L)bytes,patch)||d.b->flush(d.b)||
       d.b->read(d.b,d.id,(L)l,(L)bytes,io)||memcmp(io,patch,bytes))goto fail;
  }
  SAY("Installation verified. Eject ISO and restart from the disk.\r\nPress Enter to shut down.\r\n");
  while(key16()!=13){}
  resetSystem(2,0,0,0);return 1;
fail:
  SAY("Write or verification failed. Disk incomplete.\r\n");return 0;
}
