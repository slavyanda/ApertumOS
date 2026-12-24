#include "pci_bus.h"
// VirtIO 1.2 section 5.7. 2D resource backed by private, physically
// contiguous RAM. Send only completed damage with a fence per command.
enum {
  VG_INFO=0x100, VG_CREATE=0x101, VG_SCANOUT=0x103, VG_FLUSH=0x104,
  VG_TRANSFER=0x105, VG_ATTACH=0x106, VG_OK=0x1100, VG_DISPLAYS=0x1101,
  VG_BGRX=2, VG_FENCE=1, VG_SURFACE=1, VG_COUNT=16
};
typedef struct { U type,flags; L fence; U context,pad; } VgHeader;
typedef struct { U x,y,w,h; } VgRect;
typedef struct { VgRect rect; U enabled,flags; } VgDisplay;
typedef struct { VgHeader header; VgDisplay displays[VG_COUNT]; } VgReply;
typedef struct {
  VgHeader header;
  union {
    struct { U id,format,w,h; } create;
    struct { U id,count; L start; U bytes,pad; } attach;
    struct { VgRect rect; U screen,id; } scanout;
    struct { VgRect rect; L offset; U id,pad; } transfer;
    struct { VgRect rect; U id,pad; } flush;
  } u;
} VgCommand;
_Static_assert(sizeof(VgHeader)==24 && sizeof(VgReply)==408 && sizeof(VgCommand)==56,
               "VirtIO GPU 2D commands");
typedef struct {
  ViPci bus;
  VirtQueue control,cursor;
  VgCommand command;
  VgReply reply;
  L fence;
  U screen;
  U *surface,*saved;
  U oldPitch,oldSwap;
  int active,failed;
  Damage dirty;
} VgDevice;
static VgDevice vg;

// Only consider a display controller on an enumerated bus. Do not steal a
// functioning GOP scanout when the GPU is a secondary, headless adapter.
static U vgLocate(int primary) {
  for (U ordinal=0,dev;(dev=pciDevice(ordinal))!=0;ordinal++) {
    if (pciRead(dev)!=0x10501af4 || !(pciRead(dev+4)&2)) continue;
    U cls=pciRead(dev+8)>>16;
    if (cls==0x300 || (!primary && cls==0x380)) return dev;
  }
  return 0;
}
static int vgSubmit(U type,U size) {
  VirtQueue *q=&vg.control;
  if (q->broken || q->pending || size<sizeof(VgHeader) || size>sizeof vg.command) return 0;
  vg.command.header=(VgHeader){.type=type,.flags=VG_FENCE,.fence=++vg.fence};
  memset(&vg.reply,0,sizeof vg.reply);
  U bytes=type==VG_INFO?sizeof(VgReply):sizeof(VgHeader);
  q->desc[0]=(ViDescriptor){(L)&vg.command,size,VQ_NEXT,1};
  q->desc[1]=(ViDescriptor){(L)&vg.reply,bytes,VQ_WRITE,0};
  if (!vqPost(q,0,bytes)) return 0;
  vqKick(q);
  if (!vqWait(q,bytes)) return 0;
  VgHeader h=vg.reply.header;
  return h.type==(U)(type==VG_INFO?VG_DISPLAYS:VG_OK) &&
         (h.flags&VG_FENCE) && h.fence==vg.fence;
}
#define VG_SEND(type,field) vgSubmit(type,sizeof(VgHeader)+sizeof vg.command.u.field)
static int vgCreate(void) {
  if (!vgSubmit(VG_INFO,sizeof(VgHeader))) return 0;
  U i=0;
  while (i<VG_COUNT && !vg.reply.displays[i].enabled) i++;
  if (i==VG_COUNT) return 0;
  vg.screen=i;
  VgCommand *c=&vg.command;
  c->u.create=(typeof(c->u.create)){VG_SURFACE,VG_BGRX,W,H};
  if (!VG_SEND(VG_CREATE,create)) return 0;
  c->u.attach=(typeof(c->u.attach)){VG_SURFACE,1,(L)vg.surface,(U)surfaceBytes,0};
  if (!VG_SEND(VG_ATTACH,attach)) return 0;
  c->u.scanout=(typeof(c->u.scanout)){{0,0,W,H},vg.screen,VG_SURFACE};
  return VG_SEND(VG_SCANOUT,scanout);
}
static void vgDisable(void) {
  vg.active=0;
  vg.failed=1;
  vpReset(&vg.bus);
  video=vg.saved;
  pitch=vg.oldPitch;
  swapRGB=vg.oldSwap;
  displayValid=0;
}
static void vgInit(void) {
  U dev=vgLocate(!vgStaged),features;
  if (!dev || !viDiscover(dev,&vg.bus,16)) return;
  vg.saved=video;
  vg.oldPitch=pitch;
  vg.oldSwap=swapRGB;
  vg.surface=vgStaged?video:newPages((surfaceBytes+4095)/4096,1,PAGE_LIMIT);
  if (!vg.surface) return;
  diskBusMaster(dev);
  if (!vpBegin(&vg.bus,0,0,&features) ||
      !vqInit(&vg.bus,&vg.control,0,4,16) || !vqInit(&vg.bus,&vg.cursor,1,2,8) ||
      !vpReady(&vg.bus) || !vgCreate()) { vgDisable(); return; }
  video=vg.surface;
  pitch=W;
  swapRGB=0;
  vg.active=1;
  vg.dirty=(Damage){0,0,W,H};
  displayValid=0;
}
static void vgDamage(int l,int t,int r,int b) {
  if (!vg.active) return;
  if (l<0) l=0;
  if (t<0) t=0;
  if (r>W) r=W;
  if (b>H) b=H;
  if (l>=r || t>=b) return;
  Damage *d=&vg.dirty;
  if (d->left>l) d->left=l;
  if (d->top>t) d->top=t;
  if (d->right<r) d->right=r;
  if (d->bottom<b) d->bottom=b;
}
// The cursor is part of the staging surface. Merge the former and current
// footprints with window damage before submitting a single transfer.
static void vgPresent(void) {
  if (!vg.active) return;
  Damage d=vg.dirty;
  if (d.left>=d.right || d.top>=d.bottom) return;
  vg.dirty=(Damage){W,H,0,0};
  VgRect rect={d.left,d.top,d.right-d.left,d.bottom-d.top};
  VgCommand *c=&vg.command;
  L off=((L)rect.y*W+rect.x)*4;
  c->u.transfer=(typeof(c->u.transfer)){rect,off,VG_SURFACE,0};
  if (!VG_SEND(VG_TRANSFER,transfer)) { vgDisable(); return; }
  c->u.flush=(typeof(c->u.flush)){rect,VG_SURFACE,0};
  if (!VG_SEND(VG_FLUSH,flush)) vgDisable();
}
#undef VG_SEND
