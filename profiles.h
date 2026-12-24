// AFS3/4 profile extension. Both generations carry their own account table.
// File 0 is a logical alias of the signed-in user's pinned note. The other
// visible inode numbers stay physical, including the two directory anchors.
enum { PROFILE_BIT=0x80000000u, PROFILE_TAG=0x31555041, PROFILE_COUNT=4,
       PROFILE_LIMIT=128 };
static int currentUid, mirrorProfile;
static int profiled(void) { return fs.profiles.tag==PROFILE_TAG; }
// Cache the filtered view only after a confirmed commit. An unchanged
// keyboard/mouse event needs no reconstruction of other users' metadata.
static Index recordedView;
static int recordedUid=-1;
static int sameView(void) {
  return profiled() && currentUid>=0 && currentUid==recordedUid &&
         generation==recordedView.gen && same(&fs,&recordedView,sizeof fs);
}
static void recordView(void) {
  recordedUid=profiled()?currentUid:-1;
  if (recordedUid>=0) memcpy(&recordedView,&fs,sizeof fs);
}
static int validLogin(char *s) {
  if (!s[0]) return 0;
  for (int i=0; i<16; i++) {
    char c=s[i];
    if (!c) return 1;
    if ((c<'a' || c>'z') && (!i || ((c<'0' || c>'9') && c!='_' && c!='-'))) return 0;
  }
  return 0;
}
static U ownerOf(Profiles *p,int i) {
  return (p->owner[i/4] >> (2*(i%4)))&3;
}
static void setOwner(Profiles *p,int i,U uid) {
  int shift=2*(i%4);
  p->owner[i/4]=(p->owner[i/4]&~(3u<<shift)) | (uid<<shift);
}
static int profileValid(Index *s) {
  Profiles *p=&s->profiles;
  if (!(s->magic&PROFILE_BIT)) return p->tag==0;
  if (p->tag!=PROFILE_TAG || !p->user[0].name[0]) return 0;
  for (int u=0;u<PROFILE_COUNT;u++) {
    char *name=p->user[u].name;
    if (!*name) continue;
    if (!validLogin(name)) return 0;
    for (int j=0;j<u;j++) if (eq(name,p->user[j].name)) return 0;
    if (!u) continue;
    Home h=p->home[u-1];
    if (!h.note || h.note>=INBOX || ownerOf(p,h.note)!=(U)u ||
        s->node[h.note].type!=TXT || s->node[h.note].parent!=ROOT ||
        s->node[h.note].flags || h.theme>2 || h.palette>2 ||
        h.background>2 || h.options>15) return 0;
  }
  if (s->current>=COUNT || ownerOf(p,s->current)) return 0;
  for (int i=0;i<COUNT;i++) {
    U uid=ownerOf(p,i), parent=s->node[i].parent;
    if (!s->node[i].type) { if (uid) return 0; continue; }
    if (!p->user[uid].name[0] || (uid && (!i || i>=INBOX))) return 0;
    if (parent>ROOT || (parent<INBOX && ownerOf(p,parent)!=uid)) return 0;
  }
  return 1;
}
static int physicalSlot(int i) {
  return i || currentUid<=0 ? i : fs.profiles.home[currentUid-1].note;
}
static int privateSlot(int i) {
  if (!profiled() || i>=INBOX || !i) return 0;
  return currentUid<0 || (lastFs.node[i].type &&
    (ownerOf(&lastFs.profiles,i)!=(U)currentUid || i==physicalSlot(0)));
}
static int profileSpace(void) {
  if (!currentUid) return 1;
  int count=1;
  for (int i=1;i<INBOX;i++) count+=!!nodes[i].type;
  return currentUid>0 && count<PROFILE_LIMIT;
}

// Build a physical image for CRC and writeback. All hidden nodes come
// exclusively from the previous committed generation. A fresh home is
// reserved atomically with the new account.
static Index *profileImage(void) {
  if (!profiled()) return &fs;
  Index *next=&testFs;
  memcpy(next,&fs,sizeof fs);
  Profiles *p=&next->profiles;
  if (currentUid>0) {
    Home *h=p->home+currentUid-1;
    h->theme=fs.theme;
    h->palette=fs.palette;
    h->background=fs.background;
    h->options=fs.solid | (fs.still<<1) | (fs.ru<<2) | ((fs.speed-1)<<3);
    next->theme=lastFs.theme;
    next->palette=lastFs.palette;
    next->background=lastFs.background;
    next->solid=lastFs.solid;
    next->still=lastFs.still;
    next->ru=lastFs.ru;
    next->speed=lastFs.speed;
    next->current=lastFs.current;
    next->node[0]=lastFs.node[0];
  }
  for (int i=1;i<INBOX;i++) {
    if (privateSlot(i)) next->node[i]=lastFs.node[i];
    else setOwner(p,i,nodes[i].type ? currentUid : 0);
  }
  if (currentUid>0) next->node[physicalSlot(0)]=nodes[0];
  else for (int u=1;u<PROFILE_COUNT;u++) {
    if (!p->user[u].name[0] || lastFs.profiles.user[u].name[0]) continue;
    int i=p->home[u-1].note;
    if (!i || i>=INBOX || next->node[i].type) return 0;
    next->node[i]=(Node){.name="welcome.txt",.parent=ROOT,.type=TXT};
    setOwner(p,i,u);
  }
  next->magic|=PROFILE_BIT;
  return profileValid(next) ? next : 0;
}

// Called only after authentication with the previously committed verifiers.
// Reloading a disk must never change the account to which a password applies.
static int readIndex(int which);
static int selectProfile(int uid) {
  if ((U)uid>=PROFILE_COUNT || !mounted || !lastFs.profiles.user[uid].name[0] ||
      readIndex(slot)!=1 || !same(&testFs,&lastFs,sizeof testFs)) return 0;
  recordedUid=-1;
  memcpy(&fs,&lastFs,sizeof fs);
  currentUid=uid;
  if (uid) {
    Home h=fs.profiles.home[uid-1];
    fs.theme=h.theme;
    fs.palette=h.palette;
    fs.background=h.background;
    fs.solid=h.options&1;
    fs.still=(h.options>>1)&1;
    fs.ru=(h.options>>2)&1;
    fs.speed=1+(h.options>>3);
    fs.current=0;
    nodes[0]=nodes[h.note];
    memset(files[0],0,CAP);
    memcpy(files[0],files[h.note],nodes[0].size);
  }
  for (int i=1;i<INBOX;i++) if (privateSlot(i)) {
    nodes[i]=(Node){.parent=ROOT};
    memset(files[i],0,CAP);
  }
  return 1;
}
