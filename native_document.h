#ifndef APERTUM_NATIVE_DOCUMENT
#define APERTUM_NATIVE_DOCUMENT
_Static_assert(APT_MAP+APT_PAGE<512 && APT_PAGE>AP_FILE_PAGE+APT_PAGES,"APT1 private pages");
// Keep original line endings and tabs. Other control bytes and invalid
// UTF-8 cannot be written even by an external editor.
static int documentText(const B *text,U n) {
  U start=0;
  for (U j=0;j<=n;j++) if (j==n || text[j]=='\t' || text[j]=='\r') {
    if (!nativeText(text+start,j-start,1)) return 0;
    start=j+1;
  }
  return 1;
}
static int documentLive(NativePort *p) {
  NativeDocument *d=&p->document;
  int i=p->inode;
  return p->space && (U)i<INBOX && nodes[i].type==TXT && nodeSerial[i]==p->serial &&
         !hidden(i) && nodes[i].parent==d->parent && eq(nodes[i].name,d->name) &&
         (!d->writable || (nodes[i].parent!=INBOX && nodes[i].parent!=APPS));
}
static int documentBind(NativePort *p,int i,UserSpace *owner) {
  if (!owner || (U)i>=INBOX || nodes[i].type!=TXT || hidden(i)) return 0;
  NativeDocument *d=&p->document;
  p->space=owner;
  p->inode=i;
  p->serial=nodeSerial[i];
  d->parent=nodes[i].parent;
  d->writable=p->kind==NATIVE_EDITOR || p->kind==NATIVE_APX_WRITER;
  copy(d->name,nodes[i].name);
  return documentLive(p);
}
static void documentDrop(NativePort *p) {
  NativeDocument *d=&p->document;
  if (!d->draft) return;
  for (U j=0;j<APT_MAP;j++) p->space->pt[APT_PAGE+j]=0;
  memset(d->draft,0,APT_MAP*PAGE_BYTES);
  memset(d->original,0,CAP);
  dropPages(d->draft);
  dropPages(d->original);
  memset(d,0,sizeof *d);
}
static int documentAllocate(NativePort *p) {
  NativeDocument *d=&p->document;
  if (d->draft) return 1;
  for (U j=0;j<APT_MAP;j++) if (p->space->pt[APT_PAGE+j]) return 0;
  B *draft=newPages(APT_MAP,1,PAGE_LIMIT);
  if (!draft) return 0;
  B *original=newPages(APT_PAGES,1,PAGE_LIMIT);
  if (!original) { dropPages(draft);return 0; }
  d->draft=draft;
  d->original=original;
  userMap(p->space,APT_PAGE,draft,APT_MAP,nxBit|PTE_WRITE);
  return 1;
}
static U documentLoad(NativePort *p) {
  NativeDocument *d=&p->document;
  if (!documentLive(p)) return AP_STALE;
  U n=length(files[p->inode]);
  if (n>=CAP || !documentText((B *)files[p->inode],n)) return AP_BAD;
  if (!documentAllocate(p)) return AP_FULL;
  memset(d->draft,0,APT_MAP*PAGE_BYTES);
  memset(d->original,0,CAP);
  memcpy(d->original,files[p->inode],n);
  memcpy(d->draft,d->original,n);
  d->bytes=n;
  d->painted=d->dirty=0;
  return AP_OK;
}
static U documentSave(NativePort *p,U n) {
  NativeDocument *d=&p->document;
  if (!d->writable || (p->kind!=NATIVE_EDITOR && p->kind!=NATIVE_APX_WRITER)) return AP_DENIED;
  if (!d->draft || n>=CAP || !documentText(d->draft,n)) return AP_BAD;
  if (!documentLive(p)) return AP_STALE;
  int i=p->inode;
  // Compare all previous bytes, including the terminator. The file might
  // have been changed by a second editor, a task or the command line.
  if (memcmp(files[i],d->original,d->bytes+1)) return AP_STALE;
  if (n==d->bytes && !memcmp(d->draft,d->original,n)) { d->dirty=0;return AP_OK; }
  if (runtimeClock<d->nextWrite) return AP_BUSY;
  d->nextWrite=runtimeClock+10;
  if (!syncVolume()) return AP_IO;
  Node saved=nodes[i];
  memcpy(files[i],d->draft,n);
  memset(files[i]+n,0,CAP-n);
  changed[i]=1;
  if (!syncVolume()) {
    memcpy(files[i],d->original,CAP);
    nodes[i]=saved;
#ifdef APERTUM_AFS4
    if (afs4) a4Now[physicalSlot(i)]=a4Last[physicalSlot(i)];
#endif
    changed[i]=0;
    return AP_IO;
  }
  memcpy(d->original,files[i],CAP);
  d->bytes=n;
  d->dirty=0;
#ifdef APERTUM_DESKTOP
  if (i==file) noteClampCursor();
#endif
  return AP_OK;
}
static U documentCall(NativePort *p,ApCall *q) {
  NativeDocument *d=&p->document;
  U bytes=q->bytes,n=q->arg[1],op=q->op;
  if (q->arg[0]!=d->revision) return AP_STALE;
  if (op==AP_DOC_PAINT) {
    if (n || !d->draft || bytes!=sizeof(ApDocumentView)) return AP_BAD;
    const ApDocumentView *v=(const ApDocumentView *)q->data;
    const ApMarks *m=&v->marks;
    if (m->bytes>=CAP || m->caretRow>AP_VISIBLE || m->caretColumn>APT_COLS) return AP_BAD;
    for (U i=0;i<AP_VISIBLE;i++)
      if (m->selection[i].from>m->selection[i].to || m->selection[i].to>APT_COLS) return AP_BAD;
    if (nativePresent(p,&v->view)!=AP_OK) return AP_BAD;
    d->marks=*m;
    d->painted=1;
    d->dirty=d->bytes!=m->bytes || memcmp(d->original,d->draft,m->bytes)!=0;
    q->bytes=0;
    return AP_OK;
  }
  if (bytes || (op==AP_DOC_LOAD && n) || d->revision==~0u) return AP_BAD;
  U result=op==AP_DOC_LOAD?documentLoad(p):
           op==AP_DOC_SAVE && d->revision?documentSave(p,n):AP_BAD;
  if (result!=AP_OK) return result;
  ApDocument *info=(ApDocument *)q->data;
  *info=(ApDocument){.version=APT_VERSION,.revision=++d->revision,.page=APT_PAGE,
                     .bytes=d->bytes,.writable=d->writable};
  copy(info->name,d->name);
  q->arg[0]=q->arg[1]=0;
  q->bytes=sizeof *info;
  return AP_OK;
}
#endif
