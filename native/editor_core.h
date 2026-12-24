#ifndef APERTUM_EDITOR_CORE
#define APERTUM_EDITOR_CORE
#include "document.h"
#include "letters.h"
typedef unsigned char EdByte;
enum { ED_STEP=32, ED_HISTORY=256, ED_STORE=2*AP_FILE_LIMIT, ED_INPUT=96, ED_NONE, ED_READONLY, ED_FULL, ED_EMPTY, ED_OK };
typedef struct {
  ApWord bytes,position,anchor,serial;
} EdState;
typedef struct {
  EdState before,after;
  ApWord offset,start,removed,added;
} EdDelta;
typedef struct {
  EdByte *text,*undo,*clip;
  EdState now;
  EdDelta history[ED_HISTORY];
  ApWord first,rows,clips,depth,applied,used,serial,saved,writable;
  ApWord preferred,trail,ending;
  ApWord checkpoint[AP_FILE_LIMIT/ED_STEP];
} Editor;
static ApWord edMin(ApWord a,ApWord b) { return a<b?a:b; }
static ApWord edMax(ApWord a,ApWord b) { return a>b?a:b; }
static ApWord edLeft(const Editor *e,ApWord pos) {
  if (pos && --pos && ((e->text[pos]&192)==128 || (e->text[pos]=='\n' && e->text[pos-1]=='\r'))) --pos;
  return pos;
}
static ApWord edRight(const Editor *e,ApWord pos) {
  if (pos>=e->now.bytes) return pos;
  return pos+1+(e->text[pos]>=128 || (e->text[pos]=='\r' && e->text[pos+1]=='\n'));
}
static int edEol(EdByte c) { return c=='\n' || c=='\r'; }
static int edSpace(EdByte c) { return c==' ' || c=='\t' || edEol(c); }
static ApWord edWidth(EdByte c,ApWord col) { return c=='\t'?4-(col%4):1; }
static ApWord edWord(const Editor *e,ApWord at,int forward) {
  if (forward) {
    while (at<e->now.bytes && !edSpace(e->text[at])) at=edRight(e,at);
    while (at<e->now.bytes && edSpace(e->text[at])) at=edRight(e,at);
  } else {
    while (at && edSpace(e->text[edLeft(e,at)])) at=edLeft(e,at);
    while (at && !edSpace(e->text[edLeft(e,at)])) at=edLeft(e,at);
  }
  return at;
}
// Visual line starts are sampled every 32 rows, including the last empty
// row if the file ends in a newline. No scan ever splits a Cyrillic glyph.
static ApWord edEnd(const Editor *e,ApWord start) {
  ApWord i=start;
  for (ApWord col=0;col<APT_COLS && i<e->now.bytes && !edEol(e->text[i]);) {
    col+=edWidth(e->text[i],col);
    if (col>APT_COLS) break;
    i=edRight(e,i);
  }
  return i;
}
static ApWord edNext(const Editor *e,ApWord end) {
  if (end==e->now.bytes) return end+1;
  return edEol(e->text[end])?edRight(e,end):end;
}
static ApWord edFirst(const Editor *e,ApWord row) {
  ApWord i=e->checkpoint[row/ED_STEP];
  for (ApWord r=0;r<row%ED_STEP;r++) i=edNext(e,edEnd(e,i));
  return i;
}
static ApWord edRow(const Editor *e,ApWord pos) {
  ApWord low=0,high=(e->rows-1)/ED_STEP+1;
  while (low+1<high) {
    ApWord mid=low+(high-low)/2;
    if (e->checkpoint[mid]<=pos) low=mid;
    else high=mid;
  }
  ApWord i=e->checkpoint[low],row=low*ED_STEP;
  while (row+1<e->rows && (i=edNext(e,edEnd(e,i)))<=pos) ++row;
  return row;
}
static ApWord edColumn(const Editor *e,ApWord start,ApWord pos) {
  ApWord n=0;
  while (start<pos) { n+=edWidth(e->text[start],n);start=edRight(e,start); }
  return n;
}
static ApWord edIndex(const Editor *e,ApWord row,ApWord column) {
  ApWord start=edFirst(e,row),end=edEnd(e,start);
  for (ApWord c=0;start<end && c<column;) {
    ApWord next=c+edWidth(e->text[start],c);
    if (next>column && next-column>column-c) break;
    start=edRight(e,start);
    c=next;
  }
  return start;
}
static ApWord edBottom(const Editor *e) { return e->rows>AP_VISIBLE?e->rows-AP_VISIBLE:0; }
static ApWord edVisualRow(const Editor *e) {
  ApWord row=edRow(e,e->now.position);
  // A soft wrap has two visual positions for the same byte offset.
  return e->trail && row && edFirst(e,row)==e->now.position &&
         !edEol(e->text[e->now.position-1])?row-1:row;
}
static void edReveal(Editor *e) {
  ApWord row=edVisualRow(e);
  if (e->first>row) e->first=row;
  if (e->first+AP_VISIBLE<=row) e->first=row-AP_VISIBLE+1;
  e->first=edMin(e->first,edBottom(e));
}
static void edLayout(Editor *e) {
  e->rows=0;
  for (ApWord i=0;i<=e->now.bytes;) {
    if (!(e->rows%ED_STEP)) e->checkpoint[e->rows/ED_STEP]=i;
    ++e->rows;
    i=edNext(e,edEnd(e,i));
  }
  edReveal(e);
}
static void edBegin(Editor *e,EdByte *draft,ApWord bytes,ApWord writable) {
  e->text=draft;
  e->undo=draft+AP_FILE_LIMIT;
  e->clip=draft+AP_FILE_LIMIT+ED_STORE;
  e->now=(EdState){bytes,0,0,1};
  e->serial=e->saved=1;
  e->first=e->clips=e->depth=e->used=e->applied=e->trail=0;
  e->preferred=~0u;
  e->ending=0;
  for (ApWord j=0;j<bytes;j++) if (edEol(draft[j])) {
    if (draft[j]=='\r') e->ending=1+(draft[j+1]=='\n');
    break;
  }
  e->writable=writable;
  edLayout(e);
}
static void edCursor(Editor *e,ApWord next,int extend) {
  e->preferred=~0u;
  e->trail=0;
  e->now.position=next;
  if (!extend) e->now.anchor=next;
  edReveal(e);
}
static void edNavigate(Editor *e,ApWord key,int ctrl,int shift) {
  ApWord pos=e->now.position,anchor=e->now.anchor;
  ApWord preferred=~0u,trail=0;
  if (key==75 || key==77) {
    int right=key==77;
    if (!shift && pos!=anchor) pos=right?edMax(pos,anchor):edMin(pos,anchor);
    else if (ctrl) pos=edWord(e,pos,right);
    else pos=right?edRight(e,pos):edLeft(e,pos);
  } else {
    ApWord row=edVisualRow(e),start=edFirst(e,row);
    if (key==71) pos=ctrl?0:start;
    else if (key==79) { pos=ctrl?e->now.bytes:edEnd(e,start);trail=!ctrl && pos!=start; }
    else {
      ApWord distance=key==73 || key==81?AP_VISIBLE:1;
      preferred=e->preferred==~0u?edColumn(e,start,pos):e->preferred;
      if (key==73 || key==72) row=row>distance?row-distance:0;
      else row=edMin(e->rows-1,row+distance);
      pos=edIndex(e,row,preferred);
      trail=pos!=edFirst(e,row);
    }
  }
  edCursor(e,pos,shift);
  e->preferred=preferred;
  e->trail=trail;
  edReveal(e);
}
static ApWord edCopy(Editor *e) {
  ApWord from=edMin(e->now.position,e->now.anchor),to=edMax(e->now.position,e->now.anchor);
  if (from==to) return ED_EMPTY;
  e->clips=to-from;
  for (ApWord j=0;j<e->clips;j++) e->clip[j]=e->text[from+j];
  return ED_OK;
}
// The bounded delta store can undo a replacement of the entire file.
// Discard the redo branch before admitting a new edit. The private
// clipboard is independent and can be pasted repeatedly across undo.
static EdDelta *edRecord(Editor *e,ApWord from,ApWord to,const EdByte *source,ApWord n) {
  if (e->applied<e->depth) {
    e->used=e->history[e->applied].offset;
    e->depth=e->applied;
  }
  ApWord bytes=to-from+n,drop=0,lost=0;
  while (e->depth-drop>=ED_HISTORY || bytes>ED_STORE-(e->used-lost)) {
    EdDelta *old=&e->history[drop++];
    lost+=old->removed+old->added;
  }
  if (drop) {
    e->used-=lost;
    e->depth-=drop;
    for (ApWord j=0;j<e->used;j++) e->undo[j]=e->undo[j+lost];
    for (ApWord j=0;j<e->depth;j++) {
      e->history[j]=e->history[j+drop];
      e->history[j].offset-=lost;
    }
  }
  EdDelta *d=&e->history[e->depth++];
  *d=(EdDelta){.before=e->now,.offset=e->used,.start=from,.removed=to-from,.added=n};
  for (ApWord j=from;j<to;j++) e->undo[e->used++]=e->text[j];
  for (ApWord j=0;j<n;j++) e->undo[e->used++]=source[j];
  e->applied=e->depth;
  return d;
}
static void edReplace(Editor *e,ApWord from,ApWord remove,const EdByte *data,ApWord n) {
  ApWord end=from+remove;
  if (n>remove) {
    for (ApWord j=e->now.bytes+1;j>end;j--) e->text[j-1+n-remove]=e->text[j-1];
  } else if (n<remove) {
    for (ApWord j=end;j<=e->now.bytes;j++) e->text[j-remove+n]=e->text[j];
  }
  for (ApWord j=0;j<n;j++) e->text[from+j]=data[j];
  e->preferred=~0u;
  e->trail=0;
}
static ApWord edInsert(Editor *e,const EdByte *source,ApWord n,int erase,int words) {
  if (!e->writable) return ED_READONLY;
  ApWord from=edMin(e->now.position,e->now.anchor),to=edMax(e->now.position,e->now.anchor);
  if (from==to && erase<0) from=words?edWord(e,from,0):edLeft(e,from);
  if (from==to && erase>0) to=words?edWord(e,to,1):edRight(e,to);
  if (from==to && !n) return ED_NONE;
  ApWord old=e->now.bytes;
  if (n>=AP_FILE_LIMIT-(old-(to-from))) return ED_FULL;
  EdDelta *d=edRecord(e,from,to,source,n);
  edReplace(e,from,to-from,source,n);
  ApWord at=from+n;
  if (at && e->text[at-1]=='\r' && e->text[at]=='\n') ++at;
  d->after=e->now=(EdState){old-(to-from)+n,at,at,++e->serial};
  edLayout(e);
  return ED_OK;
}
static ApWord edUndo(Editor *e,int redo) {
  if (!e->writable) return ED_READONLY;
  if (redo) {
    if (e->applied==e->depth) return ED_EMPTY;
    EdDelta *d=&e->history[e->applied++];
    edReplace(e,d->start,d->removed,e->undo+d->offset+d->removed,d->added);
    e->now=d->after;
  } else {
    if (!e->applied) return ED_EMPTY;
    EdDelta *d=&e->history[--e->applied];
    edReplace(e,d->start,d->added,e->undo+d->offset,d->removed);
    e->now=d->before;
  }
  edLayout(e);
  return ED_OK;
}
static int edFind(Editor *e,const EdByte *text,ApWord n) {
  SearchPattern pattern;
  if (!searchCompile(&pattern,text,n)) return 0;
  ApWord pos=edMax(e->now.position,e->now.anchor);
  ApWord found=searchOffset(&pattern,e->text+pos,e->now.bytes-pos);
  if (found==~0u) {
    found=searchOffset(&pattern,e->text,e->now.bytes);
    if (found==~0u) return 0;
  } else found+=pos;
  e->now.anchor=found;
  edCursor(e,found+n,1);
  return 1;
}
#endif
