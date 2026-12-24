// Explicit file exchange with one USB data volume. No path traversal, format,
// deletion, rename or replacement. The system disk and EFI partitions
// are never exchange targets. Addresses on media are in 512-byte sectors.
enum { FAT_EOC = 0x0ffffff8, FAT_MASK = 0x0fffffff };
typedef struct {
  Drive *disk;
  L first, fat, data;
  U span, clusters, root, per, info, backup;
  U cached, entries[128];
} FatDisk;
typedef struct { L sector; U offset, first, size; int found; } FatFile;

static U fat16(const B *p) { return p[0] | ((U)p[1]<<8); }
static int fatCluster(FatDisk *v, U c) { return c >= 2 && c-2 < v->clusters; }
static L fatSector(FatDisk *v, U c) { return v->data + (L)(c-2)*v->per; }

static int fatOpen(FatDisk *v, Drive *d) {
  B b[512];
  if (!d || d == systemDrive || d->request != massIO ||
      !blockIO(d, 0, 1, b, 0) || fat16(b+510) != 0xaa55) return 0;
  L first = 0, available = d->sectors;
  if (memcmp(b+82, "FAT32   ", 8)) {
    // MBR with one data partition. Reject a GPT, ESP or ambiguous layout.
    B *p = b+446;
    if (p[4] != 11 && p[4] != 12) return 0;
    for (U i=1; i<4; i++) if (p[16*i+4]) return 0;
    first = dword(p+8);
    available = dword(p+12);
    if (!first || first >= d->sectors || available > d->sectors-first ||
        !blockIO(d, first, 1, b, 0)) return 0;
  }
  U per = b[13], reserved = fat16(b+14), span = dword(b+36), total = dword(b+32);
  L overhead = reserved + 2ULL*span;
  if (fat16(b+510) != 0xaa55 || fat16(b+11) != 512 || !per || per > 128 ||
      (per & (per-1)) || reserved < 2 || b[16] != 2 || fat16(b+17) ||
      fat16(b+19) || fat16(b+22) || !span || fat16(b+40) || fat16(b+42) ||
      total > available || total <= overhead || memcmp(b+82, "FAT32   ", 8))
    return 0;
  U clusters = (total-overhead)/per;
  if (clusters < 65525 || clusters > 0x0fffffee || clusters+2 > (L)span*128)
    return 0;
  *v = (FatDisk){d, first, first+reserved, first+overhead, span, clusters,
                 dword(b+44), per, fat16(b+48), fat16(b+50), 0, {0}};
  return fatCluster(v, v->root);
}

// Always compare the relevant sectors of both FATs before following or
// editing a link. Never accept an out-of-range, reserved or free cluster.
static int fatPair(FatDisk *v, U index, U *entries) {
  U copy[128];
  return index < v->span && blockIO(v->disk, v->fat+index, 1, entries, 0) &&
         blockIO(v->disk, v->fat+v->span+index, 1, copy, 0) &&
         !memcmp(entries, copy, 512);
}
static U fatNext(FatDisk *v, U c) {
  if (!fatCluster(v,c)) return 0;
  if (v->cached != 1+c/128) {
    if (!fatPair(v, c/128, v->entries)) return 0;
    v->cached = 1+c/128;
  }
  U value = v->entries[c%128] & FAT_MASK;
  return fatCluster(v,value) || value >= FAT_EOC ? value : 0;
}

static int fatChar(B c) {
  return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}
static int fatName(const char *s, B *name) {
  U i=0;
  memset(name,' ',11);
  for (; *s; s++) {
    B c = *s;
    if (c == '.' && i && i <= 8 && s[1]) {
      i=9; // index plus one in the extension
      continue;
    }
    if (c >= 'a' && c <= 'z') c -= 32;
    if (!fatChar(c) || i == 8 || i >= 12) return 0;
    name[i > 8 ? i-1 : i] = c;
    i++;
  }
  return i != 0;
}
static void fatPrint(const B *p) {
  char name[13];
  U n=0;
  for (U j=0; j<11; j++) {
    if (p[j] == ' ') continue;
    if (!fatChar(p[j])) return;
    if (j==8) name[n++]='.';
    name[n++]=p[j];
  }
  name[n]=0;
  logline(name);
}

static int fatFind(FatDisk *v, const B *name, FatFile *file) {
  U cluster = v->root;
  B b[512];
  for (U remaining=256; remaining;) {
    U next = fatNext(v,cluster);
    if (!next || next == cluster) return 0;
    for (U i=0; i<v->per && remaining; i++, remaining--) {
      L sector = fatSector(v,cluster)+i;
      if (!blockIO(v->disk,sector,1,b,0)) return 0;
      for (U j=0; j<512; j+=32) {
        B *p = b+j;
        if (!p[0] || p[0] == 0xe5) {
          if (!file->sector) *file = (FatFile){.sector=sector, .offset=j};
          if (!p[0]) return 1;
          continue;
        }
        if (p[11] == 15) continue;
        if (!name) {
          if (!(p[11] & 0x1e)) fatPrint(p);
        } else if (!memcmp(name,p,11)) {
          if (p[11] & 0x1e) return 0;
          *file = (FatFile){sector,j,(fat16(p+20)<<16) | fat16(p+26),dword(p+28),1};
          return 1;
        }
      }
    }
    if (next >= FAT_EOC) return 1;
    cluster = next;
  }
  return 0;
}

static B fatBuffer[CAP];
// A chain must end at exactly the declared file length. Transfer at most
// CAP per iteration, even for an unbroken run of contiguous FAT clusters.
static int fatReadFile(FatDisk *v, FatFile *f, int dst) {
  if (!f->found || (dst<0 && f->size>=CAP)) return 0;
  if (!f->size) return !f->first;
  U cluster=f->first, left=f->size;
#ifdef APERTUM_AFS4
  U crc=0;
  if (dst>=0 && !a4Reserve(dst,left)) return 0;
#endif
  while (left) {
    U chunk=left<CAP ? left : CAP, count=(chunk+511)/512, offset=0;
    while (count) {
      U next=fatNext(v,cluster), n=count<v->per ? count : v->per;
      while (n<count && next==cluster+n/v->per) {
        next=fatNext(v,next);
        n+=count-n<v->per ? count-n : v->per;
      }
      if (!next || (next>=FAT_EOC) != (count==n && left==chunk) ||
          !blockIO(v->disk,fatSector(v,cluster),n,fatBuffer+offset,0)) return 0;
      offset+=512*n;
      count-=n;
      cluster=next;
    }
#ifdef APERTUM_AFS4
    if (dst>=0) {
      crc=crcMore(crc,fatBuffer,chunk);
      memset(fatBuffer+chunk,0,offset-chunk);
      L sector=a4Now[dst].first+(f->size-left)/512;
      if (!blockIO(systemDrive,sector,offset/512,fatBuffer,1)) return 0;
    }
#endif
    left-=chunk;
  }
#ifdef APERTUM_AFS4
  if (dst>=0) {
    nodes[dst].size=f->size;
    nodes[dst].crc=crc;
    changed[dst]=0;
  }
#endif
  return 1;
}

// Mark cached free space unknown. The FAT itself is authoritative.
static int fatHints(FatDisk *v) {
  if (v->info == 0xffff) return 1;
  if (v->info != 1 || v->first+1 >= v->fat) return 0;
  U count = v->backup == 0 || v->backup == 0xffff ? 1 : 2;
  if (count == 2 && v->backup != 6) return 0;
  B hints[2][512];
  for (U i=0; i<count; ++i) {
    L addr = v->first+1+i*v->backup;
    B *b = hints[i];
    if (addr >= v->fat || !blockIO(v->disk,addr,1,b,0) || dword(b)!=0x41615252 ||
        dword(b+484)!=0x61417272 || dword(b+508)!=0xaa550000) return 0;
    memset(b+488,255,8);
  }
  for (U i=0; i<count; ++i)
    if (!blockIO(v->disk,v->first+1+i*v->backup,1,hints[i],1)) return 0;
  return 1;
}

// Reserve free cluster numbers in RAM, write payload first, then both FATs,
// then publish the short directory entry. Never overwrite an existing file.
static int fatPublish(FatDisk *v, FatFile *f, const B *name, int id, U size,
                      U *chain, U need) {
  U entries[128], used=0;
  if (!fatPair(v,0,entries) || (entries[1] & FAT_MASK) < FAT_EOC) return 0;
  for (U page=0; used < need && page<v->span && page<=((v->clusters+1)/128); page++) {
    if (!fatPair(v,page,entries)) return 0;
    for (U j=0; j<128 && used<need; j++) {
      U c = page*128+j;
      if (fatCluster(v,c) && c != v->root && !(entries[j] & FAT_MASK)) chain[used++]=c;
    }
  }
  if (need != used || (need && !fatHints(v))) return 0;
  U offset=0;
#ifdef APERTUM_AFS4
  U crc=0;
#endif
  for (U i=0; i<need;) {
    U n = 1;
    while (i+n<need && chain[i+n]==chain[i]+n && (n+1)*v->per<=CAP/512) n++;
    U bytes=n*v->per*512;
    U chunk=size-offset < bytes ? size-offset : bytes;
#ifdef APERTUM_AFS4
    if (nodes[id].type==A4_STREAM) {
      if (!blockIO(systemDrive,a4Now[id].first+offset/512,(chunk+511)/512,fatBuffer,0))
        return 0;
      crc=crcMore(crc,fatBuffer,chunk);
    } else
#endif
    memcpy(fatBuffer,files[id]+offset,chunk);
    memset(fatBuffer+chunk,0,bytes-chunk);
    if (!blockIO(v->disk,fatSector(v,chain[i]),n*v->per,fatBuffer,1)) return 0;
    offset+=chunk;
    i+=n;
  }
#ifdef APERTUM_AFS4
  if (nodes[id].type==A4_STREAM && crc!=nodes[id].crc) return 0;
#endif
  v->cached = 0;
  for (U i=0; i<need;) {
    U index=chain[i]/128;
    if (!fatPair(v,index,entries)) return 0;
    while (i<need && chain[i]/128 == index) {
      U *item = entries + chain[i]%128;
      if (*item & FAT_MASK) return 0;
      *item |= i+1 == need ? FAT_MASK : chain[i+1];
      ++i;
    }
    if (!blockIO(v->disk,v->fat+v->span+index,1,entries,1) ||
        !blockIO(v->disk,v->fat+index,1,entries,1)) return 0;
  }
  B dir[512];
  if (!blockIO(v->disk,f->sector,1,dir,0)) return 0;
  B *p = dir+f->offset;
  if (p[0] && p[0]!=0xe5) return 0;
  memset(p,0,32);
  memcpy(p,name,11);
  p[11]=32;
  p[16]=p[18]=p[24]=33; // valid FAT epoch date (1980-01-01)
  if (need) {
    p[20]=chain[0]>>16; p[21]=chain[0]>>24;
    p[26]=chain[0]; p[27]=chain[0]>>8;
  }
  memcpy(p+28,&size,4);
  return blockIO(v->disk,f->sector,1,dir,1);
}

static int fatWriteFile(FatDisk *v, FatFile *f, const B *name, int id) {
  if (f->found || !f->sector) return 0;
  U size=nodes[id].type==TXT ? (U)length(files[id]) : nodes[id].size;
  U need=(((L)size+511)/512+v->per-1)/v->per;
  if (need>v->clusters) return 0;
#ifdef APERTUM_AFS4
  if (nodes[id].type==A4_STREAM) {
    if (!mounted || !afs4 || a4Now[id].bytes!=size || !need) return 0;
    U *chain=newPages((need+1023)/1024,1,PAGE_LIMIT);
    if (!chain) return 0;
    int ok=fatPublish(v,f,name,id,size,chain,need);
    dropPages(chain);
    return ok;
  }
#endif
  U chain[CAP/512];
  return size<CAP && fatPublish(v,f,name,id,size,chain,need);
}

static int fatText(U size) {
  for (U i=0; i<size; i++) {
    B a=fatBuffer[i];
    if (!a) return 0;
    if (a < 128) continue;
    if ((a != 208 && a != 209) || ++i >= size || (fatBuffer[i] & 192) != 128) return 0;
  }
  return 1;
}

static void usbFiles(char *cmd) {
#ifdef APERTUM_USER_MODE
  if (!svcAdmin()) { logline("Administrator required"); return; }
#endif
  int list = eq(cmd,"usb ls"), get = starts((B *)cmd,"usb get ");
  if (!list && !get && !starts((B *)cmd,"usb put ")) {
    logline("usb ls | usb get NAME.TXT | usb put NAME.TXT");
    return;
  }
  FatDisk v = {0}, candidate;
  for (U i=0; i<DRIVE_LIMIT; ++i)
    if (fatOpen(&candidate,drives+i)) {
      if (v.disk) { logline("Connect only one USB data volume"); return; }
      v = candidate;
    }
  if (!v.disk) { logline("No supported USB FAT32 data volume"); return; }
  FatFile f = {0};
  B name[11];
  if (!list && !fatName(cmd+8,name)) { logline("Use an ASCII 8.3 name"); return; }
  if (!fatFind(&v,list ? 0 : name,&f)) { logline("Invalid USB directory"); return; }
  if (list) return;
  char *path = cmd+8;
  if (get) {
    if (!mounted || cwd == INBOX || cwd == APPS || !directory(cwd)) {
      logline("Select a writable folder");
      return;
    }
#ifdef APERTUM_AFS4
    if (afs4 && f.size>=CAP) {
      int id=create(cwd,path,A4_STREAM);
      if (id<0) { logline("File exists or directory full"); return; }
      if (!fatReadFile(&v,&f,id)) {
        erase(id);
        logline("Read failed or no contiguous space");
        return;
      }
    } else
#endif
    {
      if (!fatReadFile(&v,&f,-1)) { logline("USB read failed or file too large"); return; }
      int kind=fatText(f.size)?TXT:BIN;
#ifdef APERTUM_NATIVE
      if (!memcmp(name+8,"APS",3)) {
        ApsRecord r;
        if (!apsRead(fatBuffer,f.size,&r) || !r.revision || r.length!=f.size) {
          logline("Malformed APS1 package");
          return;
        }
        kind=PKG;
      }
#endif
      int id = create(cwd,path,kind);
      if (id < 0) { logline("File exists or directory full"); return; }
      memcpy(files[id],fatBuffer,f.size);
      nodes[id].size=f.size;
    }
    listDir();
    logline(syncVolume() ? "Imported" : "Local save failed");
  } else {
    int id = resolve(path);
    if (f.found) { logline("USB file already exists"); return; }
    if (id < 0 || id >= COUNT || (nodes[id].type != TXT && nodes[id].type != BIN
#ifdef APERTUM_AFS4
        && nodes[id].type != A4_STREAM
#endif
        )) {
      logline("Select a local text or binary file");
      return;
    }
    logline(fatWriteFile(&v,&f,name,id) ? "Exported" : "USB write failed");
  }
}
