#ifndef APERTUM_SHARE_STORE
#define APERTUM_SHARE_STORE
// ASR1 is an immutable offer. The sender owns the occupied space and the
// recipient explicitly accepts a copy into its own inbox. No directory,
// path, descriptor, process or capability ever crosses the session switch.
enum { ASR_MAGIC=0x31525341, ASR_LABEL=64, ASR_KEY=9+ASR_LABEL };
typedef struct {
  U magic,sender,receiver,kind,bytes,check;
  char label[ASR_LABEL];
} AsrHeader;
_Static_assert(sizeof(AsrHeader)==88,"ASR1 header");
static B shareRecord[CAP] __attribute__((aligned(4096)));

static int shareName(char *label) {
  return label && *label && *label!='@' && length(label)<ASR_LABEL && legal(label);
}
static int sharePeer(U uid) {
  return profiled() && (U)currentUid<PROFILE_COUNT && uid<PROFILE_COUNT &&
         uid!=(U)currentUid && fs.profiles.user[uid].name[0];
}
static const char shareIds[]="0123456789abcdefghijklmnopqrstuv";
_Static_assert(sizeof shareIds==PROFILE_COUNT+1,"ASR1 identity alphabet");
static void shareKey(char key[ASR_KEY],U uid,char *label) {
  copy(key,"@share-0-");
  key[7]=shareIds[uid];
  copy(key+9,label);
}
static int shareTarget(Node *n) {
  if (n->type!=APP || n->parent!=APPS || n->flags || !same(n->name,"@share-",7) ||
      n->name[8]!='-' || !shareName(n->name+9)) return -1;
  for (int i=0;i<PROFILE_COUNT;i++) if (n->name[7]==shareIds[i]) return i;
  return -1;
}
static int sharePayload(U from,U kind,B *data,U n) {
  if (kind==BIN) return 1;
  if (kind==TXT) {
    for (U j=0;j<n;j++) {
      B c=data[j];
      if (c=='\n' || c=='\r' || c=='\t' || (c>=32 && c<127)) continue;
      if ((c!=208 && c!=209) || ++j>=n) return 0;
      B d=data[j];
      if (c==208 ? !(d==129 || (d>=144 && d<=191)) :
                   !(d==145 || (d>=128 && d<=143))) return 0;
    }
    return 1;
  }
  // Executable packages are admin-only, require a trusted signature and
  // are authenticated again on receipt and installation. Never auto-run.
  ApsRecord r;
  return !from && kind==PKG && apsRead(data,n,&r) && r.revision && r.length==n && apsAllowed(r);
}
static int shareSend(U receiver,int i,char *label) {
  if (!sharePeer(receiver) || !shareName(label) || (U)i>=INBOX ||
      (nodes[i].type!=TXT && nodes[i].type!=BIN && nodes[i].type!=PKG) ||
      hidden(i) || !syncVolume()) return 0;
  char key[ASR_KEY];
  shareKey(key,receiver,label);
  if (idByName(APPS,key)>=0) return 0;
  U bytes=nodes[i].size;
  if (bytes>=CAP-sizeof(AsrHeader) ||
      !sharePayload(currentUid,nodes[i].type,(B *)files[i],bytes)) return 0;
  AsrHeader h={.magic=ASR_MAGIC,.sender=currentUid,.receiver=receiver,.kind=nodes[i].type,
               .bytes=bytes,.check=checksum(files[i],bytes)};
  copy(h.label,label);
  memcpy(shareRecord,&h,sizeof h);
  memcpy(shareRecord+sizeof h,files[i],bytes);
  int ok=apsCommit(key,shareRecord,sizeof h+bytes);
  memset(shareRecord,0,sizeof shareRecord);
  return ok;
}

// Load precisely one explicitly addressed envelope. Consult the committed
// physical owner map and allocation range, never a path from another view.
static int shareRead(U from,char *label,AsrHeader *out) {
  if (!sharePeer(from) || !shareName(label)) return 0;
  char key[ASR_KEY];
  shareKey(key,currentUid,label);
  int id=-1;
  for (int i=1;i<INBOX;i++) {
    Node *node=&lastFs.node[i];
    if (ownerOf(&lastFs.profiles,i)==from && shareTarget(node)==currentUid &&
        eq(node->name,key)) {
      if (id>=0) return 0;
      id=i;
    }
  }
  if (id<0) return 0;
  Node *n=&lastFs.node[id];
  if (n->size<sizeof *out || n->size>=CAP) return 0;
  U count=(n->size+511)/512;
  if (afs4) {
    if (a4Last[id].bytes!=n->size ||
        !blockIO(systemDrive,a4Last[id].first,count,shareRecord,0)) return 0;
  } else if (!transfer(extent(id,n->bank),shareRecord,count,0)) return 0;
  if (checksum(shareRecord,n->size)!=n->crc) return 0;
  memcpy(out,shareRecord,sizeof *out);
  B *data=shareRecord+sizeof *out;
  return out->magic==ASR_MAGIC && out->sender==from && out->receiver==(U)currentUid &&
         out->bytes==n->size-sizeof *out && !out->label[ASR_LABEL-1] && eq(out->label,label) &&
         checksum(data,out->bytes)==out->check && sharePayload(from,out->kind,data,out->bytes);
}
static int shareGet(U from,char *label,char *name) {
  AsrHeader h;
  int ok=0;
  if (sharePeer(from) && shareName(label) && legal(name) && *name!='@' &&
      idByName(INBOX,name)<0 && syncVolume() && shareRead(from,label,&h)) {
    int i=create(INBOX,name,h.kind);
    if (i>=0) {
      memcpy(files[i],shareRecord+sizeof h,h.bytes);
      nodes[i].size=h.bytes;
      if (syncVolume()) { listDir();ok=1; }
      else erase(i);
    }
  }
  memset(shareRecord,0,sizeof shareRecord);
  return ok;
}
static int shareRevoke(U receiver,char *label) {
  if (!sharePeer(receiver) || !shareName(label) || !syncVolume()) return 0;
  char key[ASR_KEY];
  shareKey(key,receiver,label);
  int i=idByName(APPS,key);
  if (i<=0 || i>=INBOX || shareTarget(nodes+i)!=(int)receiver ||
      ownerOf(&lastFs.profiles,i)!=(U)currentUid) return 0;
  Node old=nodes[i];
  nodes[i]=(Node){0};
  if (afs4) a4Now[i]=(A4Range){0};
  if (!syncVolume()) {
    nodes[i]=old;
    if (afs4) a4Now[i]=a4Last[i];
    return 0;
  }
  erase(i);
  return 1;
}
#endif
