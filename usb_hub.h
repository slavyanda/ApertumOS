// USB 1.x/2.0 hubs on xHCI. Alternate setting zero selects a single TT for a
// high-speed hub. Use the actual root port for every descendant and encode
// up to five intervening ports in the 20-bit xHCI route string.
enum { X_DEPTH=5, X_HUB_PORTS=15 };
static XDevice *xHubParent(XDevice *d) {
  if (!d->parent || !d->depth) return 0;
  for (U i=0;i<X_SLOTS;i++) {
    XDevice *p=xh.dev+i;
    if (p->slot==d->parent && p->kind==X_HUB && p->depth+1==d->depth &&
        p->port==d->port && d->child && d->child<=p->ports) return p;
  }
  return 0;
}

static int xHubPath(XDevice *d,XDevice *p,U child,U speed) {
  if (!child || child>p->ports || child>X_HUB_PORTS || !p->slot || p->depth>=X_DEPTH ||
      !speed || speed>3 || (speed==3 && p->speed!=3)) return 0;
  d->port=p->port;
  d->parent=p->slot;
  d->child=child;
  d->depth=p->depth+1;
  d->route=p->route | (child<<(4*p->depth));
  d->speed=speed;
  d->tt=speed==3?0:p->speed==3?(p->slot|(child<<8)):p->tt;
  return 1;
}

static int xHubDescribe(XDevice *d,U *think) {
  if ((d->speed!=1 && d->speed!=3) || d->depth>=X_DEPTH ||
      !xControl(d,0xa0,6,0x2900,0,7)) return 0;
  B *b=d->data;
  if (b[0]<7 || b[1]!=0x29 || !b[2] || b[2]>X_HUB_PORTS ||
      (b[2]+8u)/8u>d->packet) return 0;
  d->ports=b[2];
  *think=d->speed==3?((b[3]>>5)&3):0;
  U delay=(b[5]+4u)/5u+1;
  if (!(b[3]&2)) {
    for (U j=1;j<=d->ports;j++) if (!xControl(d,0x23,3,8,j,0)) return 0;
  }
  xDelay(delay);
  d->pending=1;
  return 1;
}

static int xHubStatus(XDevice *hub,U port,U *value) {
  if (hub->failed || !port || port>hub->ports || !xControl(hub,0xa3,0,0,port,4)) return 0;
  memcpy(value,hub->data,4);
  return 1;
}
static int xHubAck(XDevice *hub,U port,U status) {
  for (U bit=16;bit<=20;bit++)
    if ((status&(1u<<bit)) && !xControl(hub,0x23,1,bit,port,0)) return 0;
  return 1;
}
// Never accept an I/O request for a slot whose upstream link was changed
// since it was enumerated. The interrupt endpoint has a different DMA page.
static int xHubAttached(XDevice *d) {
  while (d->parent) {
    XDevice *hub=xHubParent(d);
    U status;
    if (!hub || !xHubStatus(hub,d->child,&status) || (status&0x1f001f)!=3) {
      if (hub) hub->pending=1;
      xh.changes=1;
      return 0;
    }
    d=hub;
  }
  return !d->depth;
}
static int xHubReset(XDevice *hub,U port,U *speed) {
  if (!xControl(hub,0x23,3,4,port,0)) return 0;
  for (U attempt=0;attempt<30;attempt++) {
    xDelay(2);
    U status;
    if (!xHubStatus(hub,port,&status) || !xHubAck(hub,port,status) ||
        !(status&1) || (status&0x10008)) return 0;
    if ((status&0x12)==2) {
      if ((status&0x600)==0x600) return 0;
      *speed=status&0x400?3:status&0x200?2:1;
      return 1;
    }
  }
  return 0;
}
