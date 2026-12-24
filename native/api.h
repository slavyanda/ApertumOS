#ifndef APERTUM_NATIVE_API_H
#define APERTUM_NATIVE_API_H
// Fixed, pointer-free interface shared by the shell and user programs.
// Exactly one request fits the exchange page. A private page per process
// eliminates concurrent edits while the single BSP handles its call.
typedef unsigned int ApWord;
enum { NATIVE_JOURNAL, NATIVE_VIEWER, NATIVE_MONITOR, NATIVE_FINDER, NATIVE_GRAPH, NATIVE_TALK, NATIVE_REPORT, NATIVE_EDITOR, NATIVE_KINDS };
enum {
  AP_VERSION=0x31435041u, AP_PRESENT=1, AP_WAIT, AP_DESCRIBE, AP_OPEN, AP_READ,
  AP_APPEND, AP_CLOSE, AP_TOP, AP_YIELD, AP_SEND, AP_RECEIVE,
  AP_FIND, AP_RESULTS, AP_OPEN_RESULT, AP_STATE_LOAD, AP_STATE_SAVE,
  AP_SURFACE_CREATE, AP_BLIT, AP_SURFACE_DROP,
  AP_CHANNEL_INFO, AP_CHANNEL_SEND, AP_CHANNEL_READ, AP_CHANNEL_CLOSE,
  AP_DOC_LOAD, AP_DOC_SAVE, AP_DOC_PAINT,
  AP_UNIT_INFO, AP_UNIT_ASK, AP_UNIT_TAKE, AP_UNIT_CLOSE,
  AP_HEAP_INFO, AP_HEAP_ALLOC, AP_HEAP_FREE, AP_HEAP_SEAL, AP_HEAP_RESET,
  AP_OK=0, AP_DENIED=1, AP_BAD=2, AP_MISSING=3, AP_IO=4, AP_FULL=5, AP_STALE=6, AP_BUSY=7,
  AP_RIGHT_OUTPUT=1, AP_RIGHT_KEYS=2, AP_RIGHT_READ=4, AP_RIGHT_APPEND=8,
  AP_RIGHT_TOP=16, AP_RIGHT_INFO=32, AP_RIGHT_IPC=64, AP_RIGHT_FIND=128,
  AP_RIGHT_STATE=256, AP_RIGHT_GRAPHICS=512, AP_RIGHT_CHANNEL=1024, AP_RIGHT_DOCUMENT=2048,
  AP_RIGHT_SERVICE=4096, AP_RIGHT_CLIENT=8192,
  AP_ROWS=12, AP_LINE=120, AP_TEXT=3984, AP_PROCESSES=16,
  AP_FILE_LIMIT=131072, AP_FILE_PAGE=96, AP_VISIBLE=8, AP_SCROLL=0x20000000u,
  AP_SCAN=0x10000u, AP_CLICK=0x40000000u,
  AP_COLOR_TEXT=0, AP_COLOR_DIM=1, AP_COLOR_ACCENT=2, AP_COLOR_ALERT=3
};
typedef struct {
  ApWord version, op, result, bytes;
  ApWord arg[4];
  unsigned char data[AP_TEXT];
} ApCall;
typedef struct { ApWord color; char text[AP_LINE]; } ApRow;
typedef struct { ApRow row[AP_ROWS]; ApWord first, lines; } ApView;
typedef struct {
  ApWord pid, uid, caps, ticks;
  char login[16];
} ApIdentity;
typedef struct {
  ApWord pid, state, steps, native;
  char name[48];
} ApProcess;
typedef struct {
  ApWord total, free, ticks, count;
  ApProcess tasks[AP_PROCESSES];
  // APC1 Native 12 extension. The original process table is unchanged.
  ApWord online,protectedCpus,apQuanta,ioPercent;
  ApWord privatePages[AP_PROCESSES];
} ApSnapshot;

_Static_assert(sizeof(ApWord)==4 && sizeof(ApCall)==4016, "APC1 layout");
_Static_assert(sizeof(ApView)<=AP_TEXT && sizeof(ApSnapshot)<=AP_TEXT, "message payload");
#endif
