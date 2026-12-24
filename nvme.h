// NVMe, namespace 1. Admin and I/O each use a pair of contiguous queues.
// One fixed PRP list per drive. All I/O uses the controller's aligned
// bounce buffer. Retain all DMA pages if any command does not complete.
enum { NV_DEPTH = 16, NV_LIMIT = 4, NV_SECTORS = 256,
       NV_PAGES=NV_SECTORS/(PAGE_BYTES/512) };
_Static_assert(NV_PAGES<=512 && NV_SECTORS*512==NV_PAGES*PAGE_BYTES,"PRP list bounds");
typedef struct {
  U *sq;
  volatile U *cq;
  U tail, head, phase;
} NvQueue;
typedef struct {
  volatile U *regs;
  U stride, cid;
  NvQueue q[2];
  B *bounce;
  L *prps;
  U maximum;
} NvController;
static NvController nvControllers[NV_LIMIT];
static U nvCount;

static int nvAdvance(NvQueue *q, U id, U cid) {
  volatile U *entry = q->cq + 4*q->head;
  U status = entry[3];
  if (((status >> 16) & 1) != q->phase) return 0;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  if ((status & 65535) != cid || (status >> 17) ||
      (entry[2] >> 16) != id || (entry[2] & 65535) != q->tail) return -1;
  if (++q->head == NV_DEPTH) {
    q->head = 0;
    q->phase ^= 1;
  }
  return 1;
}

static int nvSubmit(NvController *n, U id, U opcode, U ns, L first, L second,
                    U cdw10, U cdw11, U cdw12) {
  NvQueue *q = n->q + id;
  volatile U *bell = n->regs + 1024 + id * 2 * n->stride;
  U *cmd = q->sq + 16 * q->tail;
  memset(cmd, 0, 64);
  n->cid = (n->cid+1) & 65535;
  cmd[0] = opcode | (n->cid << 16);
  cmd[1] = ns;
  cmd[6] = (U)first;
  cmd[7] = first >> 32;
  cmd[8] = (U)second;
  cmd[9] = second >> 32;
  cmd[10] = cdw10;
  cmd[11] = cdw11;
  cmd[12] = cdw12;
  q->tail = (q->tail + 1) % NV_DEPTH;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  bell[0] = q->tail;
  L start = ticks;
  for (U i = 0; i < 40000000 && ticks - start < 500; ++i) {
    if ((n->regs[7] & 3) != 1) return 0;
    int ready = nvAdvance(q, id, n->cid);
    if (ready < 0) return 0;
    if (ready) {
      bell[n->stride] = q->head;
      return 1;
    }
    asm volatile("pause");
  }
  return 0;
}

// CAP.MPSMIN must be zero on this driver. Thus each MDTS unit is 4 KiB
// and zero means that the controller does not specify a transfer ceiling.
static U nvMaximum(B mdts) {
  return !mdts || mdts>=5 ? NV_SECTORS : 8u<<mdts;
}
static void nvPrepare(NvController *n,B *pool) {
  n->prps=(L *)(pool+4*PAGE_BYTES);
  n->bounce=pool+5*PAGE_BYTES;
  for (U j=1;j<NV_PAGES;j++) n->prps[j-1]=(L)n->bounce+j*PAGE_BYTES;
}
static L nvSecond(const NvController *n,U count) {
  if (count<=8) return 0;
  if (count<=16) return (L)n->bounce+PAGE_BYTES;
  return (L)n->prps;
}

static int nvIO(void *context, U op, L lba, U count, B *data) {
  NvController *n = context;
  if (op == BLOCK_FLUSH) return nvSubmit(n, 1, 0, 1, 0, 0, 0, 0, 0);
  if ((op!=BLOCK_READ && op!=BLOCK_WRITE) || !data || !count ||
      count>n->maximum || count>NV_SECTORS) return 0;
  L addr = (L)n->bounce;
  if (op == BLOCK_WRITE) memcpy(n->bounce, data, count * 512);
  if (!nvSubmit(n, 1, op == BLOCK_WRITE ? 1 : 2, 1, addr, nvSecond(n,count),
                (U)lba, lba >> 32, count - 1)) return 0;
  if (op == BLOCK_READ) memcpy(data, n->bounce, count * 512);
  return 1;
}

static L nvIdentify(NvController *n,char *serial) {
  B *id = n->bounce;
  if (!nvSubmit(n, 0, 6, 0, (L)id, 0, 1, 0, 0) || !dword(id+516)) return 0;
  U maximum=nvMaximum(id[77]);
  if (n->maximum && n->maximum!=maximum) return 0;
  n->maximum=maximum;
  for (U j=0;j<20;j++) {
    B c=id[4+j];
    serial[j]=c>=32 && c<127 ? c : '?';
  }
  if (!nvSubmit(n, 0, 6, 1, (L)id, 0, 0, 0, 0)) return 0;
  L size = qword(id);
  U fmt = id[26] & 15;
  if (!size || !qword(id+8) || (id[26] & 0x70) || fmt > id[25] ||
      (dword(id + 128 + 4*fmt) & 0xffffff) != 9u << 16) return 0;
  return size;
}

static void nvmeStart(U dev, L bar) {
  if (nvCount == NV_LIMIT || !mapDevice(bar, 4096)) return;
  volatile U *r = (volatile U *)bar;
  U cap = r[0], ext = r[1], stride = 1u << (ext & 15);
  if ((cap & 65535) < NV_DEPTH-1 || !(ext & 32) || (ext & 0xf0000) ||
      !mapDevice(bar+4096, (3*stride+1)*4)) return;
  diskBusMaster(dev);
  r[3] = ~0u; // mask interrupts
  r[5] = 0;
  if (!diskWait(r+7, 1, 0)) return;
  B *pool = newPages(5+NV_PAGES, 1, DMA_TOP);
  if (!pool) return;
  NvController *n = &nvControllers[nvCount++];
  n->regs = r;
  n->stride = stride;
  for (U i=0; i<2; ++i) {
    n->q[i].sq = (U *)(pool + 2*i*PAGE_BYTES);
    n->q[i].cq = (volatile U *)(pool + (2*i+1)*PAGE_BYTES);
    n->q[i].phase = 1;
  }
  nvPrepare(n,pool);
  r[9] = ((NV_DEPTH-1)<<16) | (NV_DEPTH-1);
  r[10] = (U)(L)n->q[0].sq;
  r[11] = 0;
  r[12] = (U)(L)n->q[0].cq;
  r[13] = 0;
  r[5] = (4 << 20) | (6 << 16) | 1;
  if (!diskWait(r+7, 3, 1)) return;
  char serial[21]={0};
  L size=nvIdentify(n,serial);
  if (!size) return;
  U config = ((NV_DEPTH-1)<<16) | 1;
  if (!nvSubmit(n, 0, 5, 0, (L)n->q[1].cq, 0, config, 1, 0) ||
      !nvSubmit(n, 0, 1, 0, (L)n->q[1].sq, 0, config, (1<<16) | 1, 0)) return;
  Drive *d = driveAdd("NVMe", n, nvIO, size, n->maximum);
  if (d) memcpy(d->serial,serial,20);
}
