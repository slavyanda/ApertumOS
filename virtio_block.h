// VirtIO 1.2 section 5.2, modern PCI block transport. Requests use a single
// contiguous data segment. Timed-out chains and DMA memory stay reserved.
enum {
  VB_SIZE_MAX=1u<<1, VB_SEG_MAX=1u<<2, VB_RO=1u<<5, VB_BLK_SIZE=1u<<6,
  VB_FLUSH=1u<<9, VB_SUPPORTED=VB_SIZE_MAX|VB_SEG_MAX|VB_RO|VB_BLK_SIZE|VB_FLUSH,
  VB_READ=0, VB_WRITE=1, VB_SYNC=4, VB_ID=8, VB_SECTORS=256, VB_LIMIT=8
};
typedef struct { U type,reserved; L sector; } VbHeader;
_Static_assert(sizeof(VbHeader)==16,"VirtIO block request");
typedef struct {
  ViPci bus;
  VirtQueue queue;
  VbHeader header;
  volatile B result;
  B *buffer;
  U features,limit;
  L sectors;
} VbDisk;
static VbDisk vbDisks[VB_LIMIT];
static U vbCount;
static int vbGeometry(const ViPci *bus,U features,L *capacity,U *limit) {
  if ((features&VB_RO) || !(features&VB_FLUSH) || bus->configBytes<24) return 0;
  volatile U *config=(volatile U *)bus->config;
  for (int i=0;i<32;i++) {
    B before=bus->common->generation;
    L sectors=config[0];
    sectors|=(L)config[1]<<32;
    U bytes=(features&VB_SIZE_MAX)?config[2]:0;
    U segments=(features&VB_SEG_MAX)?config[3]:1;
    U logical=(features&VB_BLK_SIZE)?config[5]:512;
    if (before!=bus->common->generation) continue;
    if (!sectors || sectors>(1ULL<<48) || logical!=512 || !segments ||
        (bytes && bytes<512)) return 0;
    *capacity=sectors;
    *limit=bytes && bytes<VB_SECTORS*512?bytes/512:VB_SECTORS;
    return 1;
  }
  return 0;
}
static U vbDescribe(VbDisk *d,U type,L sector,U bytes) {
  VirtQueue *q=&d->queue;
  U count=bytes?3:2;
  d->header=(VbHeader){type,0,sector};
  d->result=255;
  q->desc[0]=(ViDescriptor){(L)&d->header,sizeof(VbHeader),VQ_NEXT,1};
  if (bytes)
    q->desc[1]=(ViDescriptor){(L)d->buffer,bytes,
                              VQ_NEXT|(type==VB_WRITE?0:VQ_WRITE),2};
  q->desc[count-1]=(ViDescriptor){(L)&d->result,1,VQ_WRITE,0};
  return type==VB_WRITE?1:1+bytes;
}
static int vbRun(VbDisk *d,U type,L sector,U bytes) {
  VirtQueue *q=&d->queue;
  if (q->broken || q->pending || q->common->status!=VQ_READY) return 0;
  U writable=vbDescribe(d,type,sector,bytes);
  if (!vqPost(q,0,writable)) return 0;
  vqKick(q);
  return vqWait(q,writable) && d->result==0;
}
static int vbIO(void *context,U op,L sector,U count,B *data) {
  VbDisk *d=context;
  if (!d || d->queue.broken) return 0;
  if (op==BLOCK_FLUSH) return vbRun(d,VB_SYNC,0,0);
  if ((op!=BLOCK_READ && op!=BLOCK_WRITE) || !data || !count ||
      count>d->limit || sector>=d->sectors || count>d->sectors-sector) return 0;
  U bytes=count*512;
  if (op==BLOCK_WRITE) memcpy(d->buffer,data,bytes);
  if (!vbRun(d,op==BLOCK_WRITE?VB_WRITE:VB_READ,sector,bytes)) return 0;
  if (op==BLOCK_READ) memcpy(data,d->buffer,bytes);
  return 1;
}
// Re-read capacity, sector size and serial before the installation starts.
static L vbIdentify(VbDisk *d,char *serial) {
  L capacity;
  U limit;
  if (!vbGeometry(&d->bus,d->features,&capacity,&limit) || limit!=d->limit) return 0;
  memset(d->buffer,0,20);
  if (!vbRun(d,VB_ID,0,20)) return 0;
  for (U j=0;j<20;j++) {
    B c=d->buffer[j];
    if (!c) break;
    serial[j]=c>=32 && c<127?c:'?';
  }
  return capacity;
}
static void vbStart(U dev) {
  if (vbCount>=VB_LIMIT || !(pciRead(dev+4)&2)) return;
  VbDisk *d=vbDisks+vbCount;
  if (!viDiscover(dev,&d->bus,24)) return;
  diskBusMaster(dev);
  if (!vpBegin(&d->bus,VB_SUPPORTED,VB_FLUSH,&d->features) ||
      !vbGeometry(&d->bus,d->features,&d->sectors,&d->limit)) {
    vpReset(&d->bus);
    return;
  }
  vbCount++; // The queue may now be visible to the device.
  d->buffer=newPages(VB_SECTORS/8,1,DMA_TOP);
  if (!d->buffer || !vqInit(&d->bus,&d->queue,0,4,8) || !vpReady(&d->bus)) goto fail;
  char serial[21]={0};
  if (vbIdentify(d,serial)!=d->sectors) goto fail;
  Drive *drive=driveAdd("VirtIO Block",d,vbIO,d->sectors,d->limit);
  if (!drive) goto fail;
  memcpy(drive->serial,serial,20);
  return;
fail:
  vpReset(&d->bus);
}
