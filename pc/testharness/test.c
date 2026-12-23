/* Native x86-64 test of PE UEFI application through mock boot services.
   No physical storage or devices. The disk and graphics surfaces are anonymous
   memory. Boot stops on a mock ExitBootServices call or a shutdown request. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <setjmp.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define ABI __attribute__((ms_abi))
#define DISK_SIZE (256u << 20)
typedef uint8_t B;
typedef uint16_t W;
typedef uint32_t U;
typedef uint64_t L;
typedef L (ABI *Boot)(void*,void*);
static U u32(const B *p){U x;memcpy(&x,p,4);return x;}
static L u64(const B *p){L x;memcpy(&x,p,8);return x;}
static W u16(const B *p){W x;memcpy(&x,p,2);return x;}
static B *read_whole(const char *path,size_t *len){
    FILE *f=fopen(path,"rb");assert(f);
    struct stat st;assert(!fstat(fileno(f),&st) && S_ISREG(st.st_mode));assert(st.st_size>=512 && st.st_size<=DISK_SIZE);
    *len=st.st_size; B *bytes=malloc(*len);assert(bytes);
    assert(fread(bytes,1,*len,f)==*len);fclose(f);return bytes;
}
typedef struct{B *mem;size_t size;Boot boot;} App;
static App pe_load(const B *src,size_t len){
    assert(len>=512 && !memcmp(src,"MZ",2));
    U off=u32(src+60);assert((L)off+264<len);
    const B *hdr=src+off,*opt=hdr+24;
    assert(!memcmp(hdr,"PE\0\0",4)&&u16(hdr+4)==0x8664&&u16(opt)==0x20b&&u16(opt+68)==10);
    U entry=u32(opt+16),size=u32(opt+56),hs=u32(opt+60);
    assert(size<=512u<<20 && entry<size && hs<=len && hs<=size && u32(opt+120)==0);
    B *mem=mmap(0,size,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);assert(mem!=MAP_FAILED);
    memcpy(mem,src,hs);
    int n=u16(hdr+6);assert(n>0&&n<=20);
    const B *secs=opt+u16(hdr+20);assert(secs+40*n<=src+len);
    for(int i=0;i<n;i++){
        const B *s=secs+40*i;U raw=u32(s+20),bytes=u32(s+16),va=u32(s+12);
        assert((L)raw+bytes<=len && (L)va+bytes<=size && (L)va+u32(s+8)<=size);
        memcpy(mem+va,src+raw,bytes);
    }
    U reloc=u32(opt+152),rsize=u32(opt+156);assert(rsize>0 && (L)reloc+rsize<=size);
    L delta=(L)mem-u64(opt+24);
    for(U r=reloc;r<reloc+rsize;){
        assert(r+8<=reloc+rsize);U va=u32(mem+r),bytes=u32(mem+r+4);
        assert(bytes>=8 && bytes<=reloc+rsize-r && !(bytes&1));
        for(U j=8;j<bytes;j+=2){
            W item=u16(mem+r+j);
            if(!(item>>12))continue;
            assert((item>>12)==10);L pos=(L)va+(item&4095);assert(pos+8<=size);
            L val=u64(mem+pos)+delta;memcpy(mem+pos,&val,8);
        }
        r+=bytes;
    }
    assert(!mprotect(mem,hs,PROT_READ));
    int exec=0;
    for(int i=0;i<n;i++){
       const B *s=secs+40*i;U va=u32(s+12),vs=u32(s+8),flags=u32(s+36);
       int prot=PROT_READ;
       if(flags&0x20000000) {prot|=PROT_EXEC; if(entry>=va && entry<va+vs)exec=1;}
       if(flags&0x80000000)prot|=PROT_WRITE;
       assert(!(prot&PROT_WRITE)||!(prot&PROT_EXEC)); assert(!mprotect(mem+va,vs,prot));
    }
    assert(exec);
    return (App){mem,size,(Boot)(mem+entry)};
}
typedef struct {U id;B removable,present,logical,ro,cache;U size,align;L last;} Media;
typedef struct {L revision; Media *media; void *reset,*read,*write,*flush;} Block;
typedef struct {U version,w,h,fmt,mask[4],pitch;} Info;
typedef struct {U count,current;Info *i;L size;U *fb;L bytes;} Mode;
typedef struct {void *query,*set,*blt;Mode *m;} GOP;
static void *sys[16],*con[10],*keys[10],*bs[48],*rt[18];
static Media media,usb;
static Block disk,flash;
static void *list[3];
static B piix[]={1,1,6,0,1,1,3,1,8,0,0,0,0,0,127,255,4,0};
static B sata[]={1,1,6,0,2,31,3,18,10,0,0,0,0,0,0,0,127,255,4,0};
static B *path,*store;
static U reads,writes,flushes,lookups,ndev,dirtyread,mediachanged,noGop;
static U *frame;static void *surfaces;
static Info vids[2]={{0,1280,720,1,{0},1280},{0,1024,768,1,{0},1024}};
static Mode mode;static GOP gop;
static const char *input;
static char output[16000];static U used;
static jmp_buf stop;
enum{SHUTDOWN=1,WAITING,BEFORE_EXIT};
static L ABI out_text(void *self,W *str){
    assert(self==con);
    while(*str){assert(used+1<sizeof output);output[used++]=*str<128?*str:'?';str++;}
    output[used]=0;return 0;
}
static L ABI clear(void *self){assert(self==con);return 0;}
static L ABI key(void *self,W *k){
    assert(self==keys);if(!*input)longjmp(stop,WAITING);
    k[0]=0;k[1]=(B)*input++; return 0;
}
static L ABI reset(U type,L status,L n,void *p){assert(type==2 && !status && !n && !p);longjmp(stop,SHUTDOWN);}
static L ABI find_handles(L kind,U *id,void *k,L *count,void ***h){
    assert(kind==2&&*id==0x964e5b21&&!k);
    *count=ndev;*h=list;if(++lookups==2 && mediachanged)media.id++;
    return 0;
}
static L ABI protocol(void *handle,U *id,void **obj){
    if(handle==&disk||handle==&flash){
       if(*id==0x964e5b21){*obj=handle;return 0;}
       if(*id==0x09576e91){assert(handle==&disk);*obj=path;return 0;}
    }
    if(!noGop&&handle==&gop&&*id==0x9042a9de){*obj=&gop;return 0;}
    return 1;
}
static L ABI no_protocol(U *id,void *reg,void **obj){return 1;}
static L ABI read_blocks(Block *b,U id,L lba,L n,B *p){
    assert(b==&disk&&id==media.id&&n==65536&&lba<524288&&!(lba%128));
    assert(!((L)p&4095));reads++;memcpy(p,store+512*lba,n);
    if(dirtyread&&writes)p[1023]^=1;
    return 0;
}
static L ABI write_blocks(Block *b,U id,L lba,L n,B *p){
    assert(b==&disk&&id==media.id&&n==65536&&lba<524288&&!(lba%128));
    assert(!((L)p&4095)&&reads>=4096 && lookups==2);
    writes++;memcpy(store+512*lba,p,n);return 0;
}
static L ABI flush(Block *b){assert(b==&disk);flushes++;return 0;}
static L ABI release_pool(void *p){
    if(p==surfaces){free(surfaces);surfaces=NULL;}
    else assert(p==list||p==&vids[0]||p==&vids[1]);
    return 0;
}
static L ABI no_timer(U type){assert(type==0x80000000u);return 1;}
static L ABI query(GOP *g,U id,L *n,Info **info){assert(g==&gop&&id<2);*n=sizeof(Info);*info=&vids[id];return 0;}
static L ABI set(GOP *g,U id){assert(g==&gop&&id<2);mode.current=id;mode.i=&vids[id];return 0;}
static L ABI alloc(U kind,L len,void **p){
    assert(kind==2&&len==mode.i->w*mode.i->h*16&&surfaces==NULL);
    *p=surfaces=calloc(1,len);assert(*p);return 0;
}
static L ABI getmap(L *n,B *p,L *k,L *step,U *ver){assert(*n>=40&&surfaces);*n=40;memset(p,0,40);*k=9;*step=40;*ver=1;return 0;}
static L ABI exitboot(void *img,L k){assert(img==&sys&&k==9);longjmp(stop,BEFORE_EXIT);}
static void start(void){
    sys[6]=keys;sys[7]=&gop;sys[8]=con;sys[11]=rt;sys[12]=bs;keys[2]=keys;
    con[1]=out_text;con[6]=clear;keys[1]=key;rt[13]=reset;
    bs[7]=getmap;bs[8]=alloc;bs[9]=release_pool;bs[10]=no_timer;
    bs[19]=protocol;bs[29]=exitboot;bs[39]=find_handles;bs[40]=no_protocol;
    media=(Media){7,0,1,0,0,0,512,4096,524287};
    usb=(Media){3,1,1,0,0,0,512,4096,524287};
    disk=(Block){1,&media,0,read_blocks,write_blocks,flush};
    flash=(Block){1,&usb,0,read_blocks,write_blocks,flush};
    list[0]=&flash;list[1]=list[2]=&disk;ndev=2;path=piix;
    mode=(Mode){2,0,&vids[0],sizeof(Info),frame,1280*720*4};
    gop=(GOP){query,set,0,&mode};
    if(surfaces)free(surfaces);surfaces=NULL;
    reads=writes=flushes=lookups=used=dirtyread=mediachanged=noGop=0;output[0]=0;
    memset(frame,0,1280*720*4);
}
static void scenario(const char *name,const B *src,size_t len,const char *seq,int result,const char *must,int expectedWrites){
    App app=pe_load(src,len);
    input=seq;
    int r=setjmp(stop);
    if(!r){L status=app.boot(&sys,sys);fprintf(stderr,"Unexpected return %llu\n",(unsigned long long)status);abort();}
    assert(!munmap(app.mem,app.size));
    if(r!=result||*input || !strstr(output,must) || flushes!=writes || (expectedWrites>=0 && writes!=expectedWrites)){
        fprintf(stderr,"FAILED %s result=%d reads=%u writes=%u msg=%s\n",name,r,reads,writes,output);exit(1);
    }
    printf("PASS %-27s R=%4u W=%2u Flush=%2u %s\n",name,reads,writes,flushes,must);
}
int main(int argc,char **argv){
    assert(argc==2||argc==3);size_t len;B *src=read_whole(argv[1],&len);
    store=calloc(1,DISK_SIZE);frame=calloc(1280*720,4);assert(store&&frame);
    setbuf(stdout,NULL);alarm(60);
    start();scenario("Live menu -> ExitBoot",src,len,"1\r",BEFORE_EXIT,"",0);
    assert(mode.current==0 && frame[344*1280+260]==0x80e5ff);
    start();scenario("Safe mode -> ExitBoot",src,len,"4\r",BEFORE_EXIT,"",0);assert(mode.current==1);
    start();noGop=1;scenario("Setup without GOP",src,len,"I\033",WAITING,"Cancelled.",0);
    start();ndev=1;scenario("USB only",src,len,"I",WAITING,"No eligible disk",0);
    start();path=sata;scenario("AHCI/SATA",src,len,"I",WAITING,"No eligible disk",0);
    start();media.last=1048575;scenario("Wrong IDE size",src,len,"I",WAITING,"No eligible disk",0);
    start();media.ro=1;scenario("Read-only",src,len,"I",WAITING,"No eligible disk",0);
    start();ndev=3;scenario("Ambiguous targets",src,len,"I",WAITING,"No eligible disk",0);
    start();store[DISK_SIZE-1]=1;scenario("Nonzero very last byte",src,len,"I",WAITING,"Disk is not empty",0);assert(reads==4096);store[DISK_SIZE-1]=0;
    start();scenario("Cancel",src,len,"I\033",WAITING,"Cancelled.",0);
    start();mediachanged=1;scenario("Media replacement",src,len,"IINSTALL\r",WAITING,"Media changed",0);
    start();dirtyread=1;scenario("Readback corruption",src,len,"IINSTALL\r",WAITING,"Write or verification failed",1);memset(store,0,DISK_SIZE);
    start();scenario("Install to blank IDE0",src,len,"IINSTALL\r\r",SHUTDOWN,"Installation verified",-1);
    assert(writes>0&&reads==4096+writes&&flushes==writes);
    assert(!memcmp(store+512,"EFI PART",8)&&!memcmp(store+DISK_SIZE-512,"EFI PART",8));
    assert(!memcmp(store+12288*512,"APERTUM-VOLUME43",16));
    if(argc==3){
        size_t sz;B *ref=read_whole(argv[2],&sz);assert(sz==DISK_SIZE&&!memcmp(store,ref,sz));free(ref);
        printf("PASS Reference disk byte-identical (%u bytes)\n",DISK_SIZE);
    }
    const B *esp=store+2048*512;assert(!memcmp(esp+98*512+64,"BOOTX64 EFI",11));
    U installed_len=u32(esp+98*512+64+28);assert(installed_len<=4*1024*1024-99*512);
    start();scenario("Installed EFI -> ExitBoot",esp+99*512,installed_len,"",BEFORE_EXIT,"",0);
    puts("All mock UEFI tests passed. Execution stopped before actual ExitBootServices.");
    return 0;
}
