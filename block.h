// One outstanding request per device. A write is complete only after flush.
// Drivers own their bounce buffers, so incomplete DMA never targets a caller's
// stack or AFS data. The boot processor owns drives and serializes
// requests with a possible in-flight transfer on an AHCI or NVMe worker.
enum { BLOCK_READ, BLOCK_WRITE, BLOCK_FLUSH, DRIVE_LIMIT = 24 };
typedef int (*DiskRequest)(void *, U, L, U, B *);
typedef struct {
  char *name;
  void *context;
  DiskRequest request;
  L sectors;
  U limit, reads, writes, flushes;
  int failed, afs4;
  char serial[21];
} Drive;

static Drive drives[DRIVE_LIMIT], *systemDrive;
static int driveOverflow, ambiguousVolume;

static Drive *driveAdd(char *name, void *ctx, DiskRequest request, L sectors, U limit) {
  if (!sectors || !limit || !request) return 0;
  for (int i = 0; i < DRIVE_LIMIT; i++) {
    Drive *d = drives + i;
    if (!d->request && d != systemDrive) {
      *d = (Drive){.name=name, .context=ctx, .request=request, .sectors=sectors, .limit=limit};
      return d;
    }
  }
  driveOverflow = 1;
  return 0;
}

static void driveRemove(Drive *d) {
  if (!d) return;
  // Never bind a new device to an already mounted system disk.
  if (d == systemDrive) {
    d->failed = 1;
    d->context = 0;
    d->request = 0;
  } else memset(d, 0, sizeof *d);
}

static int blockRaw(Drive *d, L lba, U count, void *data, int write, int durable) {
  if (!d || d->failed || !d->request || !data || !count ||
      lba >= d->sectors || count > d->sectors - lba) return 0;
  B *bytes = data;
  while (count) {
    U n = count < d->limit ? count : d->limit;
    if (!d->request(d->context, write ? BLOCK_WRITE : BLOCK_READ, lba, n, bytes))
      goto failed;
    if (write) d->writes += n;
    else d->reads += n;
    lba += n;
    bytes += (L)n * 512;
    count -= n;
  }
  if (write && durable) {
    if (!d->request(d->context, BLOCK_FLUSH, 0, 0, 0)) goto failed;
    d->flushes++;
  }
  return 1;
failed:
  d->failed = 1;
  return 0;
}

#ifdef APERTUM_ASYNC
static void blockBarrier(void);
#endif
static int blockIO(Drive *d,L lba,U count,void *data,int write) {
#ifdef APERTUM_ASYNC
  blockBarrier();
#endif
  return blockRaw(d,lba,count,data,write,1);
}
