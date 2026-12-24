#ifndef APERTUM_DOCUMENT_H
#define APERTUM_DOCUMENT_H
#include "api.h"
// APT1 grants one text document opened by the interactive launcher. Only
// the draft, an undo history and the application's private clipboard
// are mapped. A kernel-only snapshot is used for conflict detection.
enum { APT_VERSION=0x31545041, APT_PAGE=144, APT_PAGES=AP_FILE_LIMIT/4096,
       APT_MAP=4*APT_PAGES, APT_COLS=54, APT_CONTROL=0x800000u, APT_SHIFT=0x400000u,
       APT_POINT=0x200000u, APT_WORD=0x100000u, APT_DRAG=0x80000u };
typedef struct {
  ApWord version,revision,page,bytes,writable;
  char name[256];
} ApDocument;
typedef struct { ApWord from,to; } ApSpan;
typedef struct {
  ApWord bytes,caretRow,caretColumn;
  ApSpan selection[AP_VISIBLE];
} ApMarks;
typedef struct { ApView view; ApMarks marks; } ApDocumentView;
_Static_assert(sizeof(ApDocument)==276 && sizeof(ApDocumentView)<=AP_TEXT,"APT1 messages");
#endif
