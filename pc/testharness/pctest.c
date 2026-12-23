#define main ide_main
#include "test.c"
#undef main
#include <strings.h>
#include "expected.h"
#define ERR(x) ((1ULL<<63)|(x))
#define LOST ERR(14)
#define CREATE ((1ULL<<63))
#define MIB (1UL<<20)
enum{ROOT,EFI,BOOT,APP,DATA,IMPORT,EXPORT,MAXN};
static const char *paths[MAXN]={"\\","\\EFI","\\EFI\\BOOT","\\EFI\\BOOT\\BOOTX64.EFI","\\EFI\\BOOT\\AFS3.DAT","\\TEST.TXT","\\proof"};
typedef struct {int exists;size_t size,cap;B *data;} Node;
typedef struct {
    L version; void *open;
    char label[24];int ro;L size,free;
    Node nodes[MAXN];int writes,created,deleted;
} Drive;
typedef struct{
    L version;
    void *open,*close,*del,*read,*write,*getpos,*setpos,*info,*setinfo,*flush;
    void *more[4];
    Drive *drive;int index;L position;int active,writable;
} Handle;
enum{NDRIVES=4};
static Drive drives[NDRIVES];
// PCI xHCI, USB messaging node (port, interface), end-of-path.
static B usbPath[]={1,1,6,0,0,20, 3,5,6,0,2,0, 127,255,4,0};
static B otherUsbPath[]={1,1,6,0,0,20, 3,5,6,0,3,0, 127,255,4,0};
static B *drivePaths[NDRIVES];
static int usbReads,usbDirectoryReads,usbFlushes,usbOpens,sawImport;
static const char sample[]="test-content-078";

static Handle handles[24];
static void *volumes[NDRIVES],*loaded[16];
static U nvol,badwrite,badread,step,emptySteps;
static int unplugInstaller,usbReadback,usbFailFlush,usbVerifyCorrupt,usbScans;
static B badUsbPath[]={1,1,6,0,0,20, 3,5,0,0,2,0, 127,255,4,0};
static int failGop;
static int cursorDisabled,watchdogDisabled,extraInput,inputProtocolCount,locCount,moveCount,failOpenEFI,mediaChange;
static U consoleMode[8]={1,0,7,0,0,1};
static L ABI cursor(void *self,B enabled){assert(self==con&&!enabled);cursorDisabled++;return 0;}
static void *exinput[5],*pointer[4];
static L pointerMode[4]={8,8,8,3};
static L ABI motion(void *this,int *state){
    assert(this==pointer);
    if(moveCount++>0)return ERR(6);
    memset(state,0,16);state[0]=15;state[1]=-23;return 0;
}
static int inDesktop,stallBudget,trace,pcKeyReady;
static L amtRead,amtWritten;
static B *sawProof;static int sawRescue;
static const char *displaykeys;
// Simulated HID boot interfaces. Keyboard reports go through the actual EFI
// callback, FIFO, HID decoding, desktop input handler and terminal parser.
typedef L (ABI *Interrupt)(void *,L,void *,U);
typedef struct {
    void *control,*bulk,*async,*sync,*iso,*asyncIso,*device,*config,*interface,*endpoint;
    int kind,opened,boot;
    Interrupt callback;
    void *context;
} MockHid;
static MockHid hid[3];
static void *usbHandles[3]={hid,hid+1,hid+2};
static int useHid,managedSkipped,rawReports,sawHid;
static L ABI hid_interface(MockHid *dev,B *d){
    assert(dev->opened);
    B desc[]={9,4,7,0,1,3,1,dev->kind,0};
    memcpy(d,desc,sizeof desc);return 0;
}
static L ABI hid_endpoint(MockHid *dev,B index,B *ep){
    assert(dev->opened&&!index);
    B desc[]={7,5,0x81,3,8,0,10};
    memcpy(ep,desc,sizeof desc);return 0;
}
static L ABI hid_control(MockHid *dev,B *req,U direction,U timeout,void *p,L n,U *result){
    assert(dev->opened&&timeout>0);
    if(req[1]==6)return ERR(3); // no Report Protocol descriptor in this fixture
    if(req[0]==0xa1){
        const B get[]={0xa1,3,0,0,7,0,1,0};
        assert(!memcmp(req,get,8)&&direction==0&&p&&n==1);
        *(B*)p=dev->boot?0:1;
    }else{
        const B set[]={0x21,0x0b,req[2],0,7,0,0,0};
        assert(!memcmp(req,set,8)&&direction==2&&!p&&!n&&req[2]<=1);
        dev->boot=!req[2];
    }
    *result=0;return 0;
}
static L ABI hid_interrupt(MockHid *dev,B endpoint,B enable,L interval,L n,Interrupt fn,void *ctx){
    assert(dev->opened&&dev->boot&&endpoint==0x81);
    if(enable)assert(fn&&ctx&&!dev->callback&&interval>0&&n==8);
    dev->callback=fn;dev->context=ctx;
    return 0;
}
static void injectHid(void) {
    MockHid *kbd=hid, *mouse=hid+1;
    if(!*displaykeys)return;
    assert(kbd->callback&&mouse->callback);
    if(!rawReports){
        B delta[]={0,12,6};
        assert(!mouse->callback(delta,sizeof delta,mouse->context,0));
    }
    char c=*displaykeys++;B report[8]={0};
    if(c=='~')report[2]=0x3d;
    else if(c=='\r')report[2]=0x28;
    else if(c==' ')report[2]=0x2c;
    else if(c=='0')report[2]=0x27;
    else if(c>='1'&&c<='9')report[2]=0x1e + (c-'1');
    else if(c>='a'&&c<='z')report[2]=4+(c-'a');
    else{assert(c>='A'&&c<='Z');report[0]=2;report[2]=4+(c-'A');}
    assert(!kbd->callback(report,8,kbd->context,0));
    memset(report,0,sizeof report);
    assert(!kbd->callback(report,8,kbd->context,0));
    rawReports++;
}
static L ABI file_open(Handle *h,Handle **ret,W *name,L flags,L attr);
static Node *node(Handle *h){assert(h->active);return h->drive->nodes+h->index;}
static L ABI file_close(Handle *h){node(h);h->active=0;return 0;}
static L ABI file_delete(Handle *h){
    Node *f=node(h);assert(h->index&&h->writable&&f->exists);
    assert((h->drive==&drives[1]&&h->index<=DATA)||(h->drive==&drives[2]&&h->index==EXPORT));
    if(h->index<=BOOT)for(int j=h->index+1;j<MAXN;j++)assert(!h->drive->nodes[j].exists);
    if(trace)printf("delete %s\n",paths[h->index]);
    h->drive->deleted++;free(f->data);*f=(Node){0};return file_close(h);
}
static L ABI file_info(Handle *h,U *id,L *size,B *p);
static L ABI file_read(Handle *h,L *bytes,B *p){
    Node *f=node(h);assert(f->exists);
    if(h->index==ROOT){
        assert(h->drive==&drives[2]);
        // Root-only entries are represented by EFI_FILE_INFO records.
        U id[4]={0x09576e92,0x11d26d3f,0xa000398e,0x3b7269c9};
        while(h->position<MAXN){
            int idx=(int)h->position;
            if((idx==EFI||idx>=IMPORT)&&h->drive->nodes[idx].exists){
                Handle listed=*h;listed.index=idx;
                L rc=file_info(&listed,id,bytes,p);
                if(!rc){h->position++;usbDirectoryReads++;}
                return rc;
            }
            h->position++;
        }
        *bytes=0;return 0;
    }
    assert(h->index>BOOT);
    if(h->index==IMPORT){assert(h->drive==&drives[2]);usbReads++;}
    if(h->index==EXPORT){assert(h->drive==&drives[2]);usbReadback++;}
    L n=*bytes;
    if(h->position>f->size)return ERR(7);
    if(n>f->size-h->position)n=f->size-h->position;
    if(n)memcpy(p,f->data+h->position,n);
    if(usbVerifyCorrupt&&h->index==EXPORT&&n)p[0]^=1;
    if(badread&&n&&h->index==APP)p[0]^=1;
    if(h->index==DATA && n>=6 && memmem(p,n,"USB078",6))sawHid=1;
    if(h->index==DATA && n>=sizeof sample-1 && memmem(p,n,sample,sizeof sample-1)) sawImport=1;
    if(h->index==DATA && n>=8 && memmem(p,n,"aperture",8)) sawProof=p;
    if(h->index==DATA && n>=11 && memmem(p,n,"savedbyboot",11)) sawRescue=1;
    h->position+=n;*bytes=n;reads++;amtRead+=n;return 0;
}
static L ABI file_write(Handle *h,L *bytes,B *p){
    Node *f=node(h);assert(f->exists&&h->index>BOOT&&h->writable&&!h->drive->ro);
    assert((h->drive==&drives[1]&&h->index<=DATA)||(h->drive==&drives[2]&&h->index==EXPORT));
    L n=*bytes;
    if(badwrite && h->index==badwrite)return ERR(7);
    assert(h->position+n <= 225*MIB);
    if(h->position+n>f->cap){
        size_t cap=f->cap?f->cap:65536;
        while(cap<h->position+n)cap*=2;
        f->data=realloc(f->data,cap);assert(f->data);f->cap=cap;
    }
    if(h->position>f->size)memset(f->data+f->size,0,h->position-f->size);
    memcpy(f->data+h->position,p,n);h->position+=n;
    if(h->position>f->size)f->size=h->position;
    writes++;h->drive->writes++;amtWritten+=n;return 0;
}
static L ABI file_setpos(Handle *h,L pos){
    Node *f=node(h);
    if(pos==~0ULL)pos=f->size;
    if(h->index<=BOOT&&pos)return ERR(3);
    h->position=pos; return 0;
}
static void setstr(W *p,const char *s){while(*s)*p++=(B)*s++;*p=0;}
static void put64(B *p,L x){memcpy(p,&x,8);}
static L ABI file_info(Handle *h,U *id,L *size,B *p){
    Node *f=node(h);
    const char *label=h->drive->label,*fn=strrchr(paths[h->index],'\\')+1;
    validate_guid(id);int fs=*id==0x09576e93;
    if(!fs&&*id!=0x09576e92){printf("unknown info ID %08x\n",*id);return ERR(3);}
    L need=fs?36+2*(strlen(label)+1):80+2*(strlen(fn)+1);
    L sz=*size;*size=need;if(sz<need||!p)return ERR(5);
    memset(p,0,need);put64(p,need);
    if(fs){
        p[8]=h->drive->ro;put64(p+16,h->drive->size);put64(p+24,h->drive->free);
        U bs=512;memcpy(p+32,&bs,4);setstr((W *)(p+36),label);
    }else{
        put64(p+8,f->size);put64(p+16,(f->size+511)&~511ULL);put64(p+72,h->index<=BOOT?16:32);setstr((W *)(p+80),fn);
    }
    return 0;
}
static L ABI file_flush(Handle *h){assert(node(h)->exists);if(h->drive==&drives[2]){usbFlushes++;if(usbFailFlush)return ERR(7);}flushes++;return 0;}
static Handle *new_handle(Drive *d,int idx,int writable){
    for(int k=0;k<24;k++)if(!handles[k].active){
        handles[k]=(Handle){0x10000,file_open,file_close,file_delete,file_read,file_write,NULL,file_setpos,file_info,NULL,file_flush,{0},d,idx,0,1,writable};
        return &handles[k];
    }
    abort();
}
static L ABI file_open(Handle *h,Handle **ret,W *name,L flags,L attr){
    assert(h->active&&h->index<=BOOT);
    Drive *d=h->drive;
    char buf[128];
    int pos=0;
    if(*name!='\\'){
       strcpy(buf,paths[h->index]);pos=strlen(buf);if(h->index!=0)buf[pos++]='\\';
    }
    while(*name){assert(*name<128&&pos<120);buf[pos++]=*name++;}buf[pos]=0;
    if(trace)printf("open vol%ld %s flags %llx attr %llx\n",d-drives,buf,(unsigned long long)flags,(unsigned long long)attr);
    int idx=0;while(idx<MAXN&&strcasecmp(buf,paths[idx]))idx++;
    if(idx==MAXN){fprintf(stderr,"unknown file: %s\n",buf);return LOST;}
    if((flags&2)&&d->ro)return ERR(8);
    if(failOpenEFI&&idx==EFI)return ERR(15);
    if(!d->nodes[idx].exists){
        if(!(flags&CREATE))return LOST;
        assert((flags&3)==3&&((idx<=BOOT)==!!(attr&16)));
        if(idx==EXPORT)assert(d==&drives[2]&&h->index==ROOT);
        else{assert(d==&drives[1]&&idx<=DATA);assert(d->nodes[idx>BOOT?BOOT:idx-1].exists);}
        d->nodes[idx].exists=1;d->created++;
    }else if(flags&CREATE){
        fprintf(stderr,"Refusing attempts to create existing file %s\n",buf);abort();
    }
    *ret=new_handle(d,idx,flags&2);return 0;
}
static L ABI open_volume(Drive *d,Handle **ret){if(d==&drives[2])usbOpens++;*ret=new_handle(d,ROOT,!d->ro);return 0;}
static L ABI locate_pc(L kind,U *id,void *k,L *count,void ***h){
    assert(kind==2&&!k);validate_guid(id);
    if(*id==0x2b2f68d6){
        usbScans++;
        if(useHid){*count=3;*h=usbHandles;return 0;}
    }
    if(*id!=0x964e5b22){*count=0;*h=NULL;return LOST;}
    if(++locCount==2&&mediaChange)drives[1].free--;
    *count=nvol-unplugInstaller;*h=volumes+unplugInstaller;return 0;
}
static L ABI protocol_pc(void *h,U *id,void **ret){
    validate_guid(id);
    if(*id==0x2b2f68d6&&useHid){*ret=h;return 0;}
    if(*id==0xdd9e7534&&extraInput){*ret=exinput;return 0;}
    if(*id==0x31878c87&&extraInput){*ret=pointer;return 0;}
    if(*id==0x5b1b31a1){assert(h==&sys);*ret=loaded;return 0;}
    if(*id==0x964e5b22||*id==0x09576e91){
        for(U j=0;j<nvol;j++)if(volumes[j]==h){
            *ret=*id==0x09576e91?(void*)drivePaths[j]:h;
            return *ret?0:LOST;
        }
        return LOST;
    }
    if(*id==0x9042a9de){if(failGop)return LOST;*ret=&gop;return 0;}
    if(trace)printf("Unsupported handle protocol %08x\n",*id);
    return LOST;
}
static L ABI locate_protocol_pc(U *id,void *reg,void **ret){
    validate_guid(id);
    if(*id==0x9042a9de){if(failGop)return LOST;*ret=&gop;return 0;}
    if(trace)printf("Unsupported locate protocol %08x\n",*id);
    return LOST;
}
static L ABI free_pc(void *p){if(p==volumes||p==volumes+1||p==usbHandles)return 0;return release_pool(p);}
// A third HID interface is already controlled by firmware and cannot be claimed.
static L ABI open_protocol(void *h,U *id,void **obj,void *agent,void *controller,U attributes){
    validate_guid(id);
    assert(useHid&&*id==0x2b2f68d6&&agent==&sys&&controller==h&&attributes==0x10);
    if(h==hid+2){managedSkipped++;return ERR(15);}
    assert(h==hid||h==hid+1);
    MockHid *d=h;assert(!d->opened);d->opened=1;*obj=h;return 0;
}
static L ABI close_protocol(void *h,U *id,void *agent,void *controller){
    validate_guid(id);assert(useHid&&agent==&sys&&h==controller);
    MockHid *d=h;assert(d->opened);d->opened=0;return 0;
}
static L ABI pc_time(B *p,void *caps){
    B tm[16]={0xea,7,12,22,13,3,4,0,0,0,0,0,0x4c,0xff,0,0};
    memcpy(p,tm,16);return 0;
}
static L ABI watchdog(L seconds,L code,L size,void *p){assert(!seconds);watchdogDisabled++;return 0;}
static L ABI pc_stall(L us){
    assert(us<5000000);step++;pcKeyReady=1;
    if(step>stallBudget)longjmp(stop,WAITING);
    if(inDesktop&&useHid)injectHid();
    if(inDesktop&&!*displaykeys&&++emptySteps>5)longjmp(stop,5);
    return 0;
}
static L ABI pc_key(void *s,W *k){
    assert(s==keys||s==exinput);
    if(s==exinput){
        inputProtocolCount++;
        if(extraInput==2)return ERR(3);
        memset(k,0,12);
    }
    if(cursorDisabled){
        inDesktop=1;
        if(useHid)return ERR(6);
        if(!*displaykeys||!pcKeyReady)return ERR(6);
        pcKeyReady=0;
        B b=*displaykeys++;
        k[0]=b=='~'?14:0;k[1]=b=='~'?0:b;return 0;
    }
    if(!*input)return ERR(6);
    B b=*input++;
    k[0]=b=='<'?4:0;k[1]=b=='<'?0:b;return 0;
}
static void init_pc(int preserve){
    if(!preserve){
        for(int i=0;i<NDRIVES;i++){
            for(int j=0;j<MAXN;j++) free(drives[i].nodes[j].data);
            drives[i]=(Drive){0x10000,open_volume,"APERTUM",0,512*MIB,500*MIB,{{1}}};
            volumes[i]=&drives[i];
        }
        strcpy(drives[0].label,"INSTALLER");
    }
    start();nvol=2;
    usbReads=usbDirectoryReads=usbFlushes=usbOpens=sawImport=0;
    unplugInstaller=usbReadback=usbFailFlush=usbVerifyCorrupt=usbScans=0;
    useHid=managedSkipped=rawReports=sawHid=0;
    for(int i=0;i<3;i++)hid[i]=(MockHid){.control=hid_control,.async=hid_interrupt,.interface=hid_interface,.endpoint=hid_endpoint,.kind=i==1?2:1};
    drivePaths[0]=usbPath;drivePaths[1]=sata;
    drivePaths[2]=usbPath;drivePaths[3]=otherUsbPath;
    memset(frame,0,1280*720*4);memset(handles,0,sizeof handles);
    failGop=cursorDisabled=watchdogDisabled=extraInput=inputProtocolCount=locCount=moveCount=failOpenEFI=mediaChange=0;
    con[8]=cursor;con[9]=consoleMode;sys[5]=keys;
    exinput[1]=pc_key;pointer[1]=motion;pointer[3]=pointerMode;
    loaded[3]=volumes[preserve?1:0];rt[3]=pc_time;
    bs[9]=free_pc;bs[19]=protocol_pc;bs[31]=pc_stall;bs[32]=watchdog;bs[35]=open_protocol;bs[36]=close_protocol;bs[39]=locate_pc;bs[40]=locate_protocol_pc;
    keys[1]=pc_key;step=emptySteps=badread=badwrite=0;amtRead=amtWritten=0;inDesktop=0;pcKeyReady=1;
    stallBudget=120;sawProof=NULL;sawRescue=0;
}
static void grab(const char *file){
    FILE *f=fopen(file,"wb");assert(f);
    U w=mode.i->w,h=mode.i->h;
    fprintf(f,"P6\n%u %u\n255\n",w,h);
    U lit=0;
    for(U i=0;i<w*h;i++){
        U x=frame[i];lit+=x!=0;
        fputc(x>>16,f);fputc(x>>8,f);fputc(x,f);
    }
    fclose(f);assert(lit>w*h/3);
}
static int runpc(const char *test,const B *src,size_t len,const char *menu,const char *desk){
    input=menu;displaykeys=desk;
    App app=pe_load(src,len);
    int result=setjmp(stop);
    if(!result){L rc=app.boot(&sys,sys);assert(!rc);result=4;}
    assert(!munmap(app.mem,app.size));assert(watchdogDisabled && (!inDesktop||cursorDisabled));
    printf("%-24s exit %d R %u (%llu bytes) W %u (%llu bytes), %u flushes, %u ticks\n",test,result,reads,(unsigned long long)amtRead,writes,(unsigned long long)amtWritten,flushes,step);
    if(trace||result==WAITING)printf("Console: %s\n",output);
    return result;
}
static void usbFixture(void){
    init_pc(1);
    unplugInstaller=1;nvol=3;
    for(U i=2;i<NDRIVES;i++){
        for(int idx=0;idx<MAXN;idx++)free(drives[i].nodes[idx].data);
        drives[i]=(Drive){0x10000,open_volume,"DATAUSB",0,1024*MIB,990*MIB,{{1}}};
    }
    Node *f=&drives[2].nodes[IMPORT];
    f->data=(B*)strdup(sample);assert(f->data);
    f->exists=1;f->size=f->cap=sizeof sample-1;
}
static void checkDataHandles(void){
    for(U i=0;i<sizeof handles/sizeof handles[0];i++)
        if(handles[i].active)assert(handles[i].drive==&drives[1]&&handles[i].index==DATA);
    assert(!drives[0].writes&&!drives[3].writes);
}
static void testUsb(const Node *app,const Node *dat,const B *installer,size_t slen){
    usbFixture();
    assert(runpc("USB scan and listing",app->data,app->size,"","~usb\rusb rescan\rusb ls\r")==5);
    assert(usbOpens&&usbScans&&usbDirectoryReads&&!writes);checkDataHandles();grab("usb-list.ppm");
    usbFixture();
    assert(runpc("Import TEST.TXT",app->data,app->size,"","~usb get TEST.TXT\rcat TEST.TXT\r")==5);
    assert(usbReads&&!drives[2].writes&&writes);
    assert(memmem(dat->data,dat->size,sample,sizeof sample-1));checkDataHandles();
    init_pc(1);unplugInstaller=1;
    assert(runpc("Read after unplug/reboot",app->data,app->size,"","~cat TEST.TXT\r")==5);
    assert(sawImport&&!writes&&!usbReads);checkDataHandles();grab("usb-read.ppm");
    usbFixture();
    assert(runpc("Protect local file",app->data,app->size,"","~usb get TEST.TXT\r")==5);
    assert(!writes&&!drives[2].created);checkDataHandles();
    usbFixture();
    assert(runpc("Export proof",app->data,app->size,"","~usb put proof\rusb put proof\r")==5);
    Node *copy=&drives[2].nodes[EXPORT];
    assert(copy->exists&&copy->size==8&&!memcmp(copy->data,"aperture",8));
    assert(usbFlushes&&usbReadback&&drives[2].created==1&&drives[2].writes==1);
    checkDataHandles();grab("usb-export.ppm");
    for(int k=0;k<8;k++){
        usbFixture();
        switch(k){
            case 0:drives[2].ro=1;break;
            case 1:nvol=4;break;
            case 2:drivePaths[2]=sata;break;
            case 3:drivePaths[2]=badUsbPath;break;
            case 4:drivePaths[2]=NULL;break;
            case 5:badwrite=EXPORT;break;
            case 6:usbFailFlush=1;break;
            case 7:usbVerifyCorrupt=1;break;
        }
        const char *scenarioNames[]={"USB read-only","Two USB volumes","SATA is not USB","Invalid USB device path","Missing device path","USB write failed","USB flush failed","USB verify failed"};
        assert(runpc(scenarioNames[k],app->data,app->size,"","~usb put proof\r")==5);
        assert(!drives[2].nodes[EXPORT].exists);
        if(k<5)assert(!writes&&!drives[2].created);
        else assert(drives[2].created==1&&drives[2].deleted==1);
        checkDataHandles();
    }
    usbFixture();
    assert(runpc("USB traversal blocked",app->data,app->size,"","~usb put ../proof\rusb get ../TEST.TXT\r")==5);
    assert(!writes&&!drives[2].created&&!usbReads);checkDataHandles();
    usbFixture();unplugInstaller=0;loaded[3]=volumes[0];nvol=2;
    assert(runpc("USB boot source excluded",installer,slen,"1","~write proof live\rusb put proof\r")==5);
    assert(!writes&&!drives[0].created);checkDataHandles();
}
int main(int argc,char **argv){
    assert(argc==3);size_t slen,plen;B *src=read_whole(argv[1],&slen),*system=read_whole(argv[2],&plen);
    setbuf(stdout,NULL);alarm(100);trace=getenv("TRACE")!=NULL;
    frame=calloc(1280*720,4);assert(frame);
    init_pc(0);
    int q=runpc("Picker: left and Enter",src,slen,"<\r","");assert(q==4 && !*input && !surfaces);
    assert(frame[344*1280+1000]==0x80e5ff);grab("picker.ppm");
    init_pc(0);
    assert(runpc("Live",src,slen,"1","")==5);assert(writes==0);grab("live.ppm");
    init_pc(0);extraInput=2;
    assert(runpc("Safe graphics, fallback",src,slen,"4","~help\r")==5);
    assert(writes==0&&mode.current==1&&inputProtocolCount==1&&moveCount>0);
    init_pc(0);assert(runpc("Power off",src,slen,"P","")==SHUTDOWN);
    init_pc(0);failGop=1;
    assert(runpc("No GOP",src,slen,"1q","")==4);assert(!writes&&strstr(output,"GOP"));
    for(int k=0;k<9;k++){
        init_pc(0);
        const char *seq="IQ";
        switch(k){
            case 0:nvol=1;strcpy(drives[0].label,"APERTUM");break;
            case 1:strcpy(drives[1].label,"OTHER");break;
            case 2:drives[1].ro=1;break;
            case 3:drives[1].free=170*MIB;break;
            case 4:drives[1].nodes[EFI].exists=1;break;
            case 5:nvol=3;break;
            case 7:failOpenEFI=1;break;
            case 8:mediaChange=1;seq="IINSTALL\rQ";break;
            case 6:seq="I\033Q";break;
        }
        const char *names[]={"Source excluded","Bad label","Read-only","Insufficient space","Existing EFI","Ambiguous volumes","Cancelled","EFI access denied","Volume changed"};
        assert(runpc(names[k],src,slen,seq,"")==4);
        assert(strstr(output,k==8?"Target changed":k==6?"Cancelled.":"No unique eligible volume"));
        assert(!writes&&!drives[1].created&&!drives[0].created&&!drives[2].created);
    }
    for(int k=0;k<3;k++){
        init_pc(0);
        badwrite=k==0?DATA:k==1?APP:0;badread=k==2;
        runpc(k==0?"Failure writing data":k==1?"Failure writing loader":"Loader verify error",src,slen,"IINSTALL\rQ","");
        assert(strstr(output,"Installation failed"));assert(drives[1].created&&drives[1].created==drives[1].deleted&&!drives[1].nodes[EFI].exists);
    }
    init_pc(0);
    runpc("Fresh install",src,slen,"IINSTALL\rQ","");
    Node *app=&drives[1].nodes[APP],*dat=&drives[1].nodes[DATA];
    assert(strstr(output,"Installation verified"));assert(drives[1].created==4&&!drives[1].deleted);
    assert(app->exists&&app->size==plen&&!memcmp(app->data,system,plen));
    assert(dat->exists&&dat->size==195*MIB);
    printf("PASS: Installed EFI identical, AFS3.DAT %zu bytes\n",dat->size);
    init_pc(1);
    extraInput=1;
    assert(runpc("First boot and write",app->data,app->size,"","~write proof aperture\r")==5);
    assert(inputProtocolCount>1&&moveCount>0);grab("write.ppm");assert(memmem(dat->data,dat->size,"aperture",8));assert(writes&&flushes);
    init_pc(1);
    assert(runpc("Second boot and read",app->data,app->size,"","~cat proof\r")==5);
    grab("read.ppm");assert(sawProof);
    init_pc(1);loaded[3]=volumes[0];
    assert(runpc("USB B: read and write",src,slen,"B","~cat proof\rwrite rescue savedbyboot\r")==5);
    assert(sawProof&&writes>=3&&flushes&&memmem(dat->data,dat->size,"savedbyboot",11));grab("boot.ppm");
    init_pc(1);
    assert(runpc("System: read USB B data",app->data,app->size,"","~cat rescue\r")==5);
    assert(!writes&&sawRescue);grab("system.ppm");
    init_pc(1);loaded[3]=volumes[0];dat->data[0]^=1;
    assert(runpc("USB B: bad signature",src,slen,"BQ","")==4);assert(!writes&&!inDesktop);dat->data[0]^=1;
    init_pc(1);loaded[3]=volumes[0];dat->size--;
    assert(runpc("USB B: truncated data",src,slen,"BQ","")==4);assert(!writes&&!inDesktop);dat->size++;
    init_pc(1);loaded[3]=volumes[0];strcpy(drives[1].label,"OTHER");
    assert(runpc("USB B: wrong label",src,slen,"BQ","")==4);assert(!writes&&!inDesktop);strcpy(drives[1].label,"APERTUM");
    init_pc(1);loaded[3]=volumes[0];drives[1].ro=1;
    assert(runpc("USB B: readonly",src,slen,"BQ","")==4);assert(!writes&&!inDesktop);drives[1].ro=0;
    init_pc(1);loaded[3]=volumes[0];nvol=3;drives[2]=drives[1];
    assert(runpc("USB B: two installations",src,slen,"BQ","")==4);assert(!writes&&!inDesktop);memset(&drives[2],0,sizeof(Drive));
    testUsb(app,dat,src,slen);
    init_pc(1);unplugInstaller=useHid=1;
    const char *hidScript="~usb rescan\rwrite hid USB078\rcat hid\r";
    assert(runpc("HID raw keyboard/mouse",app->data,app->size,"",hidScript)==5);
    assert(managedSkipped&&rawReports==strlen(hidScript)&&usbScans>=2&&writes);
    assert(memmem(dat->data,dat->size,"USB078",6));grab("usb-hid.ppm");
    init_pc(1);
    assert(runpc("HID file after restart",app->data,app->size,"","~cat hid\r")==5);
    assert(sawHid&&!writes);
    init_pc(1);
    assert(runpc("Many file revisions",app->data,app->size,"","~write a one\rappend a two\rwrite b word\rwrite c third\rwrite d fourth\rwrite proof newest\r")==5);
    assert(writes>=18&&flushes==writes);
    init_pc(1);assert(runpc("Restart after revisions",app->data,app->size,"","~cat proof\r")==5);
    assert(!writes);grab("revisions.ppm");
    size_t ma=4096*512, mb=(4096+512)*512;
    assert(u32(dat->data+ma)==0x33534641 && u32(dat->data+mb)==0x33534641);
    size_t active=u32(dat->data+ma+4)>u32(dat->data+mb+4)?ma:mb;
    dat->data[active+28]^=1;
    init_pc(1);assert(runpc("Broken index recovery",app->data,app->size,"","~cat proof\r")==5);
    assert(sawProof&&!writes);grab("recovery.ppm");
    dat->data[active+28]^=1;
    init_pc(1);dat->data[0]^=1;
    assert(runpc("Reject damaged store",app->data,app->size,"q","")==4);assert(!writes);dat->data[0]^=1;
    init_pc(1);dat->size--;
    assert(runpc("Reject truncated store",app->data,app->size,"q","")==4);assert(!writes);dat->size++;
    init_pc(1);drives[1].ro=1;
    assert(runpc("Reject readonly store",app->data,app->size,"q","")==4);assert(!writes);
    printf("Validated EFI GUID coverage 0x%x\n",seenGuid);assert(seenGuid==0x7ff);
    puts("PASS PC setup, Live, USB file transfers, target and failure checks, install, reboot and data persistence.");
    return 0;
}
