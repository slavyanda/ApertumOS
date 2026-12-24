// One APF1 stage owns a fresh process and finishes by returning to the
// normal exit gate. It has no APC1 port and no syscall grants.
#include "flow_ops.h"
__attribute__((section(".entry")))
void start(ApFlowReply *reply,void *privateRam,const ApFlow *f,const FlowByte *input,
           FlowByte *output,ApWord *workspace) {
  (void)privateRam;
  flowTransform(reply,f,input,output,workspace);
}
