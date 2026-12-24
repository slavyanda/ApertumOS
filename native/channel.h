#ifndef APERTUM_CHANNEL_API
#define APERTUM_CHANNEL_API
#include "api.h"
// APM1 uses a distinct grant. Only the interactive shell can connect two
// windows, both in the authenticated session. There is no global namespace.
enum { APM_MAX=AP_TEXT, APM_DEPTH=4, AP_CHANNEL_EVENT=0x08000000u };
#endif
