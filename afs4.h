// The allocation map belongs to an index generation. Unallocated sectors
// have no on-disk links. Reject inconsistent maps before following any LBA.
enum { A4_MAP = INDEX_SECTORS, A4_MAP_SECTORS = COUNT*sizeof(A4Range)/512,
       A4_START = A4_BASE + A4_POOL };
_Static_assert(A4_MAP + A4_MAP_SECTORS <= A4_STRIDE, "AFS4 slot");
#ifdef APERTUM_USER_MODE
_Static_assert(A4_MAP+A4_MAP_SECTORS<=PROFILE_EXTRA && PROFILE_EXTRA+PROFILE_SECTORS<=A4_STRIDE,
               "AID2 must fit after the AFS4 allocation map");
#endif
static A4Range a4Now[COUNT], a4Last[COUNT], a4Probe[COUNT];
static L a4Top(L sectors) { return (sectors-33) & ~7ULL; }
static L a4Blocks(L bytes) { return ((bytes+4095)>>12)*A4_PAGE; }
static U a4Size(L bytes) { return bytes > 0xffffffffu ? 0xffffffffu : (U)bytes; }
static int a4Valid(Node *t, A4Range *map, L sectors) {
  L end = a4Top(sectors);
  if (sectors < SSD_MIN || sectors > (1ULL<<48)) return 0;
  for (int i=0; i<COUNT; i++) {
    A4Range r = map[i];
    if (t[i].bank || t[i].size != a4Size(r.bytes) ||
        (t[i].type == A4_STREAM && r.bytes < CAP)) return 0;
    if (!r.bytes) {
      if (r.first) return 0;
      continue;
    }
    if (!t[i].type || t[i].type == DIR || r.first < A4_START || (r.first&7) ||
        r.first >= end || r.bytes > (end-r.first)*512) return 0;
    for (int j=0; j<i; j++)
      if (map[j].bytes && r.first < map[j].first + a4Blocks(map[j].bytes) &&
          map[j].first < r.first + a4Blocks(r.bytes)) return 0;
  }
  return 1;
}

#ifdef APERTUM_USER_MODE
// AID2 grants a separate large-file budget. File count remains subject to
// the ordinary entry quota. Count allocated 4 KiB blocks, including trash.
static int a4ProfileValid(Index *s,A4Range *map) {
  L used[PROFILE_COUNT]={0};
  for (int i=1;i<INBOX;i++) if (s->node[i].type==A4_STREAM) {
    U uid=ownerOf(&s->profiles,i);
    if (!uid) continue;
    if (uid>=PROFILE_COUNT || s->profiles.tag!=PROFILE_WIDE) return 0;
    used[uid]+=a4Blocks(map[i].bytes);
    if (used[uid]>(L)s->profiles.streamMiB[uid]*2048) return 0;
  }
  return 1;
}
static L a4StreamUsed(U uid) {
  L used=0;
  for (int i=1;i<INBOX;i++) if (lastFs.node[i].type==A4_STREAM &&
      ownerOf(&lastFs.profiles,i)==uid) used+=a4Blocks(a4Last[i].bytes);
  return used*512;
}
static int a4StreamAllowed(L bytes) {
  if (!currentUid) return 1;
  if ((U)currentUid>=PROFILE_COUNT || fs.profiles.tag!=PROFILE_WIDE) return 0;
  L limit=(L)fs.profiles.streamMiB[currentUid]<<20;
  return bytes<=limit && a4StreamUsed(currentUid)<=limit-a4Blocks(bytes)*512;
}
#endif

// Search down from the backup GPT. Protect both the committed generation
// and earlier reservations in this transaction, including on an I/O retry.
static A4Range a4Pinned[2]; // in-flight source and unpublished output
static int a4Find(int id,L bytes,A4Range *result) {
  if (!mounted || !afs4 || !systemDrive || systemDrive->failed) return 0;
  if (!bytes) { *result=(A4Range){0}; return 1; }
  L top=a4Top(systemDrive->sectors);
  if (bytes > (top-A4_START)*512) return 0;
  L need=a4Blocks(bytes);
  while (top >= A4_START+need) {
    L base=top-need, next=top;
    for (int j=0; j<COUNT*2+2; ++j) {
      if (j==id) continue;
      A4Range r=j<COUNT ? a4Now[j] : j<COUNT*2 ? a4Last[j-COUNT] : a4Pinned[j-COUNT*2];
      if (r.bytes && r.first < next && r.first+a4Blocks(r.bytes)>base)
        next=r.first;
    }
    if (next==top) {
      *result=(A4Range){base,bytes};
      return 1;
    }
    top=next;
  }
  return 0;
}

static int a4Reserve(int id,L bytes) {
  return (U)id<COUNT && a4Find(id,bytes,a4Now+id);
}

static char *decimal64(L n) {
  static char digits[21];
  int i=20;
  do { digits[--i]='0'+n%10; n/=10; } while (n);
  return digits+i;
}
static void a4Log(char *label, L value) {
  char row[80];
  copy(row,label);
  copy(row+length(row),decimal64(value));
  logline(row);
}
static void a4Space(void) {
  L pool=a4Top(systemDrive->sectors)-A4_START, free=pool;
  for (int i=0; i<COUNT; ++i) free-=a4Blocks(a4Now[i].bytes);
  a4Log("AFS4 disk MiB  ",systemDrive->sectors/2048);
  a4Log("Data MiB       ",pool/2048);
  a4Log("Free MiB       ",free/2048);
}

// A stream never resides in the editor's per-file buffer. A negative source
// generates a test file. A negative destination does a read-only CRC pass.
static int a4Stream(int src, int dst, L size, B pattern) {
  static B buf[CAP];
#ifdef APERTUM_USER_MODE
  if (dst>=0 && !a4StreamAllowed(size)) return 0;
#endif
  if (!afs4 || !mounted || (dst>=0 && !a4Reserve(dst,size))) return 0;
  if (src<0) memset(buf,pattern,CAP);
  U crc=0;
  for (L offset=0; offset<size; offset+=CAP) {
    U n = size-offset>CAP ? CAP : (U)(size-offset);
    U count=(n+511)/512;
    if (src>=0 && !blockIO(systemDrive,a4Now[physicalSlot(src)].first+offset/512,count,buf,0)) return 0;
    crc=crcMore(crc,buf,n);
    if (dst>=0 && !blockIO(systemDrive,a4Now[dst].first+offset/512,count,buf,1)) return 0;
  }
  if (src>=0 && crc!=nodes[src].crc) return 0;
  if (dst>=0) {
    nodes[dst].size=a4Size(size);
    nodes[dst].crc=crc;
    changed[dst]=0;
  }
  return 1;
}
