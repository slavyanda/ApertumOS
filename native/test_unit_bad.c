// A service that sends an invalid greeting on every launch.
#include "unit.h"
__attribute__((section(".entry")))
void start(ApService *s) { serve(s,ASU_SUCCESS,AP_TEXT+1); }
