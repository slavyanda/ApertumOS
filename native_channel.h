#ifndef APERTUM_NATIVE_CHANNEL
#define APERTUM_NATIVE_CHANNEL
// APM1. A token names one pairing, never a PID or an address. Only the BSP
// handles calls while the sending and receiving user contexts are stopped.
// Inline storage in each port bounds memory and follows session suspension.
static U channelSerial;
static int channelReady(int a) {
  if (a<A1_END || a>=APP_END || currentUid<0 || !win[a].active ||
      !proc[a].pid || proc[a].halted) return 0;
  NativePort *p=nativePorts+(a-A1_END);
  return p->uid==(U)currentUid && p->caps==nativeRights(p->kind) &&
         (p->caps&AP_RIGHT_CHANNEL);
}
static int channelIndex(U pid) {
  for (int a=A1_END;a<APP_END;a++)
    if (proc[a].pid==pid && channelReady(a)) return a;
  return -1;
}
static void channelNotify(int a) {
  NativePort *p=nativePorts+(a-A1_END);
  p->signal=1;
  if (p->pending) proc[a].wake=0;
}
static int channelPeer(int a) {
  if (!channelReady(a)) return -1;
  NativeChannel *c=&nativePorts[a-A1_END].channel;
  int b=c->slot;
  if (!c->token || a==b || !channelReady(b) || proc[b].pid!=c->pid) return -1;
  NativeChannel *other=&nativePorts[b-A1_END].channel;
  return other->slot==a && other->pid==proc[a].pid && other->token==c->token?b:-1;
}
static int channelPair(int a,int b) {
  if (a==b || !channelReady(a) || !channelReady(b) || channelSerial==~0u) return 0;
  NativeChannel *x=&nativePorts[a-A1_END].channel,*y=&nativePorts[b-A1_END].channel;
  if (x->token || y->token) return 0;
  U token=++channelSerial;
  x->token=y->token=token;
  x->pid=proc[b].pid;
  y->pid=proc[a].pid;
  x->slot=b;
  y->slot=a;
  channelNotify(a);
  channelNotify(b);
  return 1;
}
static int channelCut(int a) {
  if (a<A1_END || a>=APP_END) return 0;
  NativeChannel *c=&nativePorts[a-A1_END].channel;
  if (!c->token) return 0;
  int b=c->slot;
  // A window can be marked inactive just before releaseProcess.
  if (b>=A1_END && b<APP_END && b!=a) {
    NativeChannel *other=&nativePorts[b-A1_END].channel;
    if (other->slot==a && other->token==c->token) {
      memset(other,0,sizeof *other);
      channelNotify(b);
    }
  }
  memset(c,0,sizeof *c);
  channelNotify(a);
  return 1;
}
static U channelCall(NativePort *p,Process *process,ApCall *q) {
  int a=channelIndex(process->pid);
  if (a<0 || p!=nativePorts+(a-A1_END) || process!=proc+a) return AP_DENIED;
  U n=q->bytes,token=q->arg[0],op=q->op;
  if (op==AP_CHANNEL_SEND ? (!n || n>APM_MAX) : n) return AP_BAD;
  if (op==AP_CHANNEL_INFO && token) return AP_BAD;
  q->arg[0]=q->bytes=0;
  int b=channelPeer(a);
  if (b<0) return op==AP_CHANNEL_INFO?AP_MISSING:AP_STALE;
  NativeChannel *c=&p->channel,*other=&nativePorts[b-A1_END].channel;
  if (op==AP_CHANNEL_INFO) {
    q->arg[0]=c->token;
    q->arg[1]=c->pid;
    q->arg[2]=c->count;
    q->arg[3]=APM_DEPTH-other->count;
    return AP_OK;
  }
  if (!token || c->token!=token) return AP_STALE;
  if (op==AP_CHANNEL_CLOSE) {
    channelCut(a);
    return AP_OK;
  }
  if (op==AP_CHANNEL_SEND) {
    if (other->count==APM_DEPTH) return AP_FULL;
    if (c->sent==~0u) return AP_STALE;
    NativePacket *msg=&other->queue[(other->head+other->count)%APM_DEPTH];
    memcpy(msg->data,q->data,n);
    msg->bytes=n;
    msg->sequence=q->arg[0]=++c->sent;
    other->count++;
    channelNotify(b);
    return AP_OK;
  }
  if (op!=AP_CHANNEL_READ) return AP_BAD;
  if (!c->count) return AP_BUSY;
  NativePacket *msg=&c->queue[c->head];
  memcpy(q->data,msg->data,msg->bytes);
  q->bytes=msg->bytes;
  q->arg[0]=msg->sequence;
  q->arg[1]=c->pid;
  memset(msg,0,sizeof *msg);
  c->head=(c->head+1)%APM_DEPTH;
  if (c->count--==APM_DEPTH) channelNotify(b);
  return AP_OK;
}
#endif
