// One unpublished AFS4 stream transaction per session. Its source and new
// extent remain pinned independently of the two committed generations.
// The worker receives a private copy of the drive descriptor. The BSP never
// enters the same controller while that descriptor is in flight.
enum { STREAM_IDLE, STREAM_BUSY, STREAM_OK, STREAM_CANCELLED, STREAM_FAILED };
enum { STREAM_CHUNK=512*1024 };
typedef struct {
  Drive drive;
  L readAt,writeAt;
  U bytes,crc;
  int final,ok;
} StreamChunk;
typedef struct {
  int state,src,dir;
  U sourceSerial,parentSerial,expected,uid,crc,submitted;
  L length,done,start,elapsed,lastDraw;
  char name[256];
} Stream;
static Stream stream;
static StreamChunk streamChunk;
static B streamBuffer[STREAM_CHUNK] __attribute__((aligned(64)));
static U streamTicket;
static int streamPending;

static int streamActive(void) { return stream.state==STREAM_BUSY; }
static void streamPart(void *arg) {
  StreamChunk *c=arg;
  U count=(c->bytes+511)/512;
  if (c->readAt && !blockRaw(&c->drive,c->readAt,count,streamBuffer,0,0)) return;
  c->crc=crcMore(c->crc,streamBuffer,c->bytes);
  if (c->writeAt) {
    memset(streamBuffer+c->bytes,0,count*512-c->bytes);
    // Data sectors are unreachable until the index commits. A single
    // successful FLUSH after the last part makes all previous parts durable.
    if (!blockRaw(&c->drive,c->writeAt,count,streamBuffer,1,c->final)) return;
  }
  c->ok=1;
}
static int streamCollect(int wait) {
  if (!streamPending) return 1;
  if (streamTicket) {
    if (wait) smpJoin(streamTicket);
    else if (!smpCollect(streamTicket)) return 0;
  }
  streamTicket=0;
  streamPending=0;
  const Drive *d=&streamChunk.drive;
  if (systemDrive && systemDrive->context==d->context && systemDrive->request==d->request) {
    systemDrive->reads+=d->reads;
    systemDrive->writes+=d->writes;
    systemDrive->flushes+=d->flushes;
    systemDrive->failed|=d->failed;
  } else streamChunk.ok=0;
  if (streamChunk.ok) {
    stream.done+=streamChunk.bytes;
    stream.crc=streamChunk.crc;
  }
  return 1;
}
static void blockBarrier(void) { streamCollect(1); }
static void streamEnd(int state) {
  blockBarrier();
  stream.state=state;
  stream.elapsed=ticks-stream.start;
  memset(a4Pinned,0,sizeof a4Pinned);
  memset(&streamChunk,0,sizeof streamChunk);
  memset(streamBuffer,0,sizeof streamBuffer);
  if (state==STREAM_FAILED) logline("I/O failed or source changed");
  if (state==STREAM_CANCELLED) logline("I/O cancelled");
  if (state==STREAM_OK) logline(stream.dir<0 ? "CRC OK":"OK");
}
static void streamForget(void) {
  if (streamActive()) streamEnd(STREAM_CANCELLED);
  memset(&stream,0,sizeof stream);
}
static void streamCancel(void) {
  if (streamActive()) streamEnd(STREAM_CANCELLED);
  else logline("No active transfer");
}
static void streamInfo(void) {
  static char *names[]={"idle","busy","complete","cancelled","failed"};
  char text[64]="I/O  ";
  copy(text+5,names[stream.state]);
  logline(text);
  if (stream.state==STREAM_IDLE) return;
  a4Log("Bytes done     ",stream.done);
  a4Log("Bytes planned  ",stream.length);
  a4Log("Elapsed ticks  ",streamActive()?ticks-stream.start:stream.elapsed);
  a4Log("Worker chunks  ",stream.submitted);
}
static int streamDestination(int dir,char *name) {
  return dir>=0 && dir<=ROOT && dir!=INBOX && dir!=APPS && directory(dir) &&
         (dir==ROOT || !hidden(dir)) && legal(name) && idByName(dir,name)<0;
}
static int streamStart(int src,int dir,char *name,L length,B pattern) {
  if (streamActive() || !mounted || !afs4 || !systemDrive || systemDrive->failed ||
      currentUid<0 || length<CAP || (src<0 && dir<0)) return 0;
  if (dir>=0 && (!profileSpace() || !streamDestination(dir,name))) return 0;
  if (src>=0 && (src>=INBOX || nodes[src].type!=A4_STREAM || hidden(src))) return 0;
  if (!syncVolume()) return 0;
  A4Range source={0},dest={0};
  if (src>=0) {
    source=a4Now[physicalSlot(src)];
    if (!source.first || source.bytes!=length) return 0;
  }
  if (dir>=0 && (!a4StreamAllowed(length) || !a4Find(-1,length,&dest))) return 0;
  a4Pinned[0]=source;
  a4Pinned[1]=dest;
  stream=(Stream){.state=STREAM_BUSY,.uid=currentUid,.start=ticks,.lastDraw=ticks,
                  .src=src,.dir=dir,.length=length,.sourceSerial=src>=0?nodeSerial[src]:0,
                  .expected=src>=0?nodes[src].crc:0,.parentSerial=dir>=0?nodeSerial[dir]:0};
  if (dir>=0) copy(stream.name,name);
  if (src<0) memset(streamBuffer,pattern,sizeof streamBuffer);
  crcInit();
  streamChunk.ok=1;
  logline("I/O started   io status   io cancel");
  return 1;
}
static int streamReferences(void) {
  if (!mounted || !afs4 || !systemDrive || systemDrive->failed || currentUid<0 ||
      (U)currentUid!=stream.uid) return 0;
  int i=stream.src;
  if (i>=0 && (nodeSerial[i]!=stream.sourceSerial || nodes[i].type!=A4_STREAM ||
      nodes[i].crc!=stream.expected || hidden(i) ||
      a4Now[physicalSlot(i)].first!=a4Pinned[0].first ||
      a4Now[physicalSlot(i)].bytes!=stream.length)) return 0;
  return stream.dir<0 || (nodeSerial[stream.dir]==stream.parentSerial &&
                          streamDestination(stream.dir,stream.name));
}
static int streamPublish(void) {
  if (stream.src>=0 && stream.crc!=stream.expected) return 0;
  if (stream.dir<0) return 1;
  if (!syncVolume() || !streamReferences() || !a4StreamAllowed(stream.length)) return 0;
  int j=create(stream.dir,stream.name,A4_STREAM);
  if (j<0) return 0;
  a4Now[j]=a4Pinned[1];
  nodes[j].size=a4Size(stream.length);
  nodes[j].crc=stream.crc;
  changed[j]=0;
  if (!syncVolume()) { erase(j); return 0; }
  listDir();
  return 1;
}
// Submit at most one bounded transfer per turn. USB BOT shares its event
// ring with input, so it remains on the BSP. PCI disk DMA targets only
// the controller's existing bounce buffer, never a caller's stack.
static int streamTick(void) {
  if (!streamActive() || !streamCollect(0)) return 0;
  if (!streamChunk.ok || !streamReferences()) {
    streamEnd(STREAM_FAILED);
    return 1;
  }
  if (stream.done==stream.length) {
    streamEnd(streamPublish()?STREAM_OK:STREAM_FAILED);
    return 1;
  }
  int parallel=streamCanOffload(systemDrive);
  U cap=parallel?STREAM_CHUNK:CAP;
  L remaining=stream.length-stream.done;
  U n=remaining>cap?cap:(U)remaining;
  streamChunk=(StreamChunk){.drive=*systemDrive,.bytes=n,.crc=stream.crc,.final=n==remaining};
  streamChunk.drive.reads=streamChunk.drive.writes=streamChunk.drive.flushes=0;
  if (stream.src>=0) streamChunk.readAt=a4Pinned[0].first+stream.done/512;
  if (stream.dir>=0) streamChunk.writeAt=a4Pinned[1].first+stream.done/512;
  streamPending=1;
  if (parallel) streamTicket=smpSubmit(streamPart,&streamChunk);
  if (streamTicket) ++stream.submitted;
  else streamPart(&streamChunk);
  if (ticks-stream.lastDraw<10) return 0;
  stream.lastDraw=ticks;
  return 1;
}
