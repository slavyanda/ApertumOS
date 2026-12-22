// UEFI-only installer. Restrict the target to a PIIX primary master.
typedef struct {U id; B removable,present,logical,ro,cache; U size,align; L last;} Media;
typedef struct {L revision; Media *media; Fn reset,read,write,flush;} Block;
static int primary(B *p){
 int pci=0;
 for(int n=0;n<16;n++){
  U len=p[2]+256*p[3];
  if(len<4 || len>1024 || p[0]==127)return 0;
  if(p[0]==1 && p[1]==1 && len==6)pci=p[4]==1 && p[5]==1;
  if(p[0]==3 && p[1]==1 && len==8)
    return pci && !p[4] && !p[5] && !p[6] && !p[7] && p[8]==127;
  p+=len;
 }
 return 0;
}
static Block *target(void){
 U id[]={0x964e5b21,0x11d26459,0xa000398e,0x3b7269c9};
 U path[]={0x09576e91,0x11d26d3f,0xa000398e,0x3b7269c9};
 void **handles=0; L count=0; Block *found=0;
 if(services[39]((void*)2,id,0,&count,&handles))return 0;
 for(L j=0;j<count;j++){
  Block *b=0; B *p=0;
  if(services[19](handles[j],id,&b)||!b||!b->media)continue;
  Media *m=b->media;
  if(!m->present||m->logical||m->ro||m->removable||m->size!=512||m->last!=524287||m->align>4096)continue;
  if(services[19](handles[j],path,&p)||!p||!primary(p))continue;
  if(found){found=0;break;}found=b;
 }
 services[9](handles);return found;
}
static B io[65536] __attribute__((aligned(4096)));
extern const B payload[];
static int installDisk(void){
 Block *b=target();
 if(!b){SAY("No eligible disk. Use i440fx, IDE0 master, 256 MiB.\r\n");return 0;}
 U id=b->media->id;
 SAY("Target: IDE0 primary master, 256 MiB. Checking every sector...\r\n");
 for(L l=0;l<524288;l+=128){
  if(b->read(b,id,l,65536,io)){SAY("Read error. No writes.\r\n");return 0;}
  for(U i=0;i<65536;i++)if(io[i]){SAY("Disk is not empty. Installation blocked. No writes.\r\n");return 0;}
 }
 SAY("Blank disk. Create GPT, EFI and Apertum AFS3 on IDE0?\r\nType INSTALL in uppercase and press Enter. Any other input cancels.\r\n");
 for(char *s="INSTALL\r";*s;s++)if(key16()!=*s){SAY("Cancelled. No writes.\r\n");return 0;}
 if(target()!=b||b->media->id!=id){SAY("Media changed. Cancelled.\r\n");return 0;}
 for(int j=CHUNKS-1;j>=0;j--){
  const B *src=payload+j*65540;
  U sector;memcpy(&sector,src,4);
  if(sector>524288-128 || sector%128)return 0;
  memcpy(io,src+4,sizeof io);
  if(b->write(b,id,(L)sector,65536,io)||b->flush(b)||b->read(b,id,(L)sector,65536,io))goto fail;
  for(int i=0;i<65536;i++)if(io[i]!=src[4+i])goto fail;
 }
 SAY("Installation verified. Eject ISO and restart from IDE0.\r\nPress Enter to shut down.\r\n");
 while(key16()!=13){}
 resetSystem(2,0,0,0);return 1;
 fail:SAY("Write or verification failed. Disk incomplete.\r\n");return 0;
}
