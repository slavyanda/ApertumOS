// Intel High Definition Audio codec discovery. The controller supplies
// hdaVerb(cad,nid,command,&answer). Build an output-only route to one DAC.
// Connection indices are indices in the expanded (not encoded) list.
enum { HD_NODES=128, HD_DEPTH=12, HD_INPUTS=16, HD_FORMAT=0x11, HD_TAG=1 };
typedef struct {
  U cap;
  B kind,count,link[HD_INPUTS],select,priority;
} HdNode;
typedef struct {
  U address,group,first,end,vendor,pcm,formats,ampIn,ampOut;
  B chain[HD_DEPTH],length;
  HdNode widgets[HD_NODES];
} HdCodec;
static int hdQuery(HdCodec *c,U id,U cmd,U *value) {
  return id<HD_NODES && hdaVerb(c->address,id,cmd,value);
}
static int hdSet(HdCodec *c,U id,U cmd) {
  U response;
  return hdQuery(c,id,cmd,&response);
}
static int hdExpand(HdNode *w,U entry,U flag) {
  U end=entry&(flag-1),first=end;
  if (!end || end>=HD_NODES) return 0;
  if (entry&flag) {
    if (!w->count || end<=w->link[w->count-1]) return 0;
    first=w->link[w->count-1]+1;
  }
  if (end-first+1>HD_INPUTS-w->count) return 0;
  for (U i=first;i<=end;i++) w->link[w->count++]=i;
  return 1;
}
static int hdConnections(HdCodec *c,U id) {
  HdNode *w=&c->widgets[id];
  U n,word=0;
  if (!hdQuery(c,id,0xf000e,&n)) return 0;
  U bits=(n&128)?16:8,flag=1u<<(bits-1),per=32/bits;
  n&=127;
  if (!n || n>HD_INPUTS) return 0;
  for (U j=0;j<n;j++) {
    if (j%per==0 && !hdQuery(c,id,0xf0200|j,&word)) return 0;
    if (!hdExpand(w,word&((flag<<1)-1),flag)) return 0;
    word>>=bits;
  }
  return 1;
}
static int hdScanNode(HdCodec *c,U id) {
  HdNode *w=&c->widgets[id];
  if (!hdQuery(c,id,0xf0009,&w->cap)) return 0;
  w->kind=(w->cap>>20)&15;
  if (w->cap&512) return 0; // digital outputs are separate paths
  if (w->kind==0) {
    U pcm=c->pcm,formats=c->formats;
    if (w->cap&16) {
      if (!hdQuery(c,id,0xf000a,&pcm) || !hdQuery(c,id,0xf000b,&formats)) return 0;
    }
    return (w->cap&1) && (pcm&0x20040)==0x20040 && (formats&1);
  }
  if (w->kind==4) {
    U caps,cfg;
    if (!hdQuery(c,id,0xf000c,&caps) || !(caps&16) ||
        !hdQuery(c,id,0xf1c00,&cfg) || cfg>>30==1) return 0;
    U device=(cfg>>20)&15;
    if (device>2) return 0;
    w->priority=device==1?1:device==0?2:3; // speaker, line out, headphones
  } else if (w->kind!=2 && w->kind!=3) return 0;
  return (w->cap&256) && hdConnections(c,id);
}
static int hdRoute(HdCodec *c,U id,U depth,U *left) {
  if (id<c->first || id>=c->end || depth>=HD_DEPTH || !*left) return 0;
  (*left)--;
  HdNode *w=&c->widgets[id];
  if (w->kind==255 || (depth && w->kind==4)) return 0;
  for (U j=0;j<depth;j++) if (c->chain[j]==id) return 0;
  c->chain[depth]=id;
  if (!w->kind) { c->length=depth+1;return 1; }
  for (U j=0;j<w->count;j++) {
    if (hdRoute(c,w->link[j],depth+1,left)) { w->select=j;return 1; }
  }
  return 0;
}
static int hdAmp(HdCodec *c,U id,int output,U index) {
  U amp=output?c->ampOut:c->ampIn;
  if ((c->widgets[id].cap&8) && !hdQuery(c,id,output?0xf0012:0xf000d,&amp)) return 0;
  U zero=amp&127,steps=(amp>>8)&127;
  if (zero>steps) zero=steps;
  // Program left and right channels together. Do not select any inputs
  // outside the route. Mute unused mixer inputs if supported.
  if (!output && c->widgets[id].kind==2 && (amp>>31))
    for (U j=0;j<c->widgets[id].count;j++)
      if (j!=index && !hdSet(c,id,0x37080|(j<<8))) return 0;
  return hdSet(c,id,(output?0x3b000:0x37000)|(index<<8)|zero);
}
static int hdProgram(HdCodec *c) {
  for (U j=c->length;j--;) {
    U id=c->chain[j];
    HdNode *w=&c->widgets[id];
    if ((w->cap&1024) && !hdSet(c,id,0x70500)) return 0;
    if (w->kind!=2 && w->count>1 && !hdSet(c,id,0x70100|w->select)) return 0;
    if (!w->kind) {
      if (!hdSet(c,id,0x20000|HD_FORMAT) || !hdSet(c,id,0x70600|(HD_TAG<<4))) return 0;
    }
    if ((w->cap&2) && !hdAmp(c,id,0,w->kind==2?w->select:0)) return 0;
    if ((w->cap&4) && !hdAmp(c,id,1,0)) return 0;
    if (w->kind==4) {
      U caps;
      if (!hdQuery(c,id,0xf000c,&caps)) return 0;
      if ((caps&65536) && !hdSet(c,id,0x70c02)) return 0;
      if (!hdSet(c,id,w->priority==3 && (caps&8)?0x707c0:0x70740)) return 0;
    }
  }
  return 1;
}
static int hdGroup(HdCodec *c,U group) {
  U n;
  c->group=group;
  if (!hdQuery(c,group,0xf0004,&n)) return 0;
  c->first=(n>>16)&255;
  c->end=c->first+(n&255);
  if (!c->first || c->first<=group || c->first>=c->end || c->end>HD_NODES ||
      !hdSet(c,group,0x70500) ||
      !hdQuery(c,group,0xf000a,&c->pcm) || !hdQuery(c,group,0xf000b,&c->formats) ||
      !hdQuery(c,group,0xf000d,&c->ampIn) || !hdQuery(c,group,0xf0012,&c->ampOut)) return 0;
  memset(c->widgets,0,sizeof c->widgets);
  for (U i=c->first;i<c->end;i++)
    if (!hdScanNode(c,i)) c->widgets[i].kind=255;
  U left=4096;
  for (U p=1;p<=3;p++)
    for (U i=c->first;i<c->end;i++)
      if (c->widgets[i].priority==p && hdRoute(c,i,0,&left)) return hdProgram(c);
  return 0;
}
static int hdProbe(HdCodec *c,U address) {
  U roots;
  c->address=address;
  if (address>=15 || !hdQuery(c,0,0xf0000,&c->vendor) || !c->vendor || c->vendor==~0u ||
      !hdQuery(c,0,0xf0004,&roots)) return 0;
  U first=(roots>>16)&255,end=first+(roots&255);
  if (!first || end>HD_NODES) return 0;
  for (U i=first;i<end;i++) {
    U type;
    if (!hdQuery(c,i,0xf0005,&type)) return 0;
    if ((type&255)==1 && hdGroup(c,i)) return 1;
  }
  return 0;
}
