#ifndef APERTUM_FLOW_OPS
#define APERTUM_FLOW_OPS
#include "flow_api.h"
#include "letters.h"
#include "channel_text.h"
typedef struct { unsigned char *data; ApWord n; } FlowWriter;
typedef unsigned char FlowByte;
_Static_assert(APF_PATTERN==APD_TERM,"shared literal length");

static int flowPut(FlowWriter *w,const FlowByte *data,ApWord bytes) {
  if (bytes>=APF_LIMIT-w->n) return 0;
  for (ApWord i=0;i<bytes;i++) w->data[w->n++]=data[i];
  return 1;
}
static int flowByte(FlowWriter *w,FlowByte value) { return flowPut(w,&value,1); }
static int flowNumber(FlowWriter *w,ApWord value) {
  FlowByte digits[10];
  ApWord n=0;
  do { digits[n++]='0'+value%10; } while ((value/=10));
  while (n) if (!flowByte(w,digits[--n])) return 0;
  return 1;
}
static ApWord flowEnd(const FlowByte *p,ApWord i,ApWord n) {
  while (i<n && p[i]!='\n') i++;
  return i;
}
static int flowCompare(const FlowByte *p,ApWord a,ApWord b,ApWord n) {
  while (a<n && b<n && p[a]!='\n' && p[b]!='\n') {
    if (p[a]!=p[b]) return (int)p[a]-(int)p[b];
    ++a;
    ++b;
  }
  return (a<n && p[a]!='\n')-(b<n && p[b]!='\n');
}
// Stable bottom-up merge sort over offsets. The input snapshot itself
// never moves. No recursion or variable-sized arrays on the user stack.
static ApWord *flowSort(const FlowByte *p,ApWord n,ApWord *a,ApWord count,int descending) {
  ApWord *b=a+count;
  for (ApWord gap=1;gap<count;gap*=2) {
    for (ApWord base=0;base<count;base+=gap*2) {
      ApWord middle=base+gap<count?base+gap:count;
      ApWord end=middle+gap<count?middle+gap:count;
      ApWord i=base,j=middle;
      for (ApWord at=base;at<end;at++) {
        int left=j==end;
        if (!left && i<middle) {
          int order=flowCompare(p,a[i],a[j],n);
          left=descending?order>=0:order<=0;
        }
        b[at]=left?a[i++]:a[j++];
      }
    }
    ApWord *swap=a;
    a=b;
    b=swap;
  }
  return a;
}
static ApWord flowOrder(const ApFlow *f,const FlowByte *p,FlowWriter *w,ApWord *offset) {
  ApWord count=0,n=f->bytes;
  for (ApWord i=0;i<n;i=flowEnd(p,i,n)+1) {
    if (count>=f->words/2) return APF_BAD;
    offset[count++]=i;
  }
  if (f->filter.op==APF_SORT) offset=flowSort(p,n,offset,count,f->filter.value);
  for (ApWord j=0;j<count;j++) {
    ApWord i=offset[f->filter.op==APF_REVERSE?count-j-1:j];
    if (!flowPut(w,p+i,flowEnd(p,i,n)-i) || !flowByte(w,'\n')) return APF_FULL;
  }
  return APF_OK;
}
static ApWord flowCount(const ApFlow *f,const FlowByte *p,FlowWriter *w) {
  ApWord values[5]={0,0,0,f->bytes,0};
  int inWord=0;
  for (ApWord i=0;i<f->bytes;i++) {
    FlowByte c=p[i];
    int word=c!=' ' && c!='\n' && c!='\r' && c!='\t';
    values[1]+=c=='\n';
    values[2]+=word && !inWord;
    values[4]+=(c&192)!=128;
    inWord=word;
  }
  ApWord mode=f->filter.value;
  if (mode>4) return APF_BAD;
  if (mode) flowNumber(w,values[mode]);
  else for (ApWord i=1;i<=3;i++) {
    if (i>1) flowByte(w,' ');
    flowNumber(w,values[i]);
  }
  flowByte(w,'\n');
  return APF_OK;
}
static void flowLower(FlowByte *p,ApWord n) {
  for (ApWord i=0;i<n;i++) {
    if (p[i]>='A' && p[i]<='Z') p[i]+=32;
    else if (p[i]==208 && i+1<n) {
      if (p[i+1]==129) { p[i]=209; p[i+1]=145; }
      else if (p[i+1]>=144 && p[i+1]<=159) p[i+1]+=32;
      else if (p[i+1]>=160 && p[i+1]<=175) { p[i]=209; p[i+1]-=32; }
      i++;
    }
  }
}

static ApWord flowFilter(const ApFlow *f,const FlowByte *p,FlowWriter *w,ApWord *offset) {
  const ApFilter *a=&f->filter;
  if (f->version!=APF_VERSION || f->bytes>=APF_LIMIT || a->op<APF_COPY ||
      a->op>APF_REVERSE || f->stage>=APF_STAGES) return APF_BAD;
  ApWord n=f->bytes;
  if (a->op==APF_SORT || a->op==APF_REVERSE) return flowOrder(f,p,w,offset);
  if (a->op==APF_COUNT) return flowCount(f,p,w);
  if (a->op==APF_COPY || a->op==APF_UPPER || a->op==APF_LOWER) {
    if (!flowPut(w,p,n)) return APF_FULL;
    if (a->op==APF_UPPER) packetUpper(w->data,n);
    if (a->op==APF_LOWER) flowLower(w->data,n);
    return APF_OK;
  }
  SearchPattern pattern;
  int match=a->op==APF_MATCH || a->op==APF_REJECT;
  if (match && !searchCompile(&pattern,a->pattern,a->bytes)) return APF_BAD;
  ApWord first=0,count=0;
  if (a->op==APF_TAIL) {
    for (ApWord i=0;i<n;i=flowEnd(p,i,n)+1) ++first;
    first=first>a->value?first-a->value:0;
  }
  for (ApWord i=0;i<n;) {
    ApWord start=i,end=flowEnd(p,i,n);
    i=end+(end<n);
    if (a->op==APF_HEAD && count>=a->value) break;
    if (count++<first) continue;
    if (match && ((searchOffset(&pattern,p+start,end-start)!=~0u)!=(a->op==APF_MATCH))) continue;
    if (a->op==APF_UNIQ) {
      ApWord repeat=1;
      while (i<n && !flowCompare(p,start,i,n)) {
        i=flowEnd(p,i,n)+1;
        ++repeat;
      }
      if (a->value && (!flowNumber(w,repeat) || !flowByte(w,' '))) return APF_FULL;
    }
    if (a->op==APF_LINES && (!flowNumber(w,count) || !flowByte(w,' '))) return APF_FULL;
    if (!flowPut(w,p+start,end-start) || !flowByte(w,'\n')) return APF_FULL;
  }
  return APF_OK;
}
static void flowTransform(ApFlowReply *reply,const ApFlow *f,const FlowByte *input,
                          FlowByte *output,ApWord *workspace) {
  FlowWriter w={output,0};
  ApWord status=flowFilter(f,input,&w,workspace);
  *reply=(ApFlowReply){APF_VERSION,f->job,f->pid,f->stage,status,status?0:w.n};
}
#endif
