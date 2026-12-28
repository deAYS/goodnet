#pragma once

#include <windows.h>

#ifdef WVSHIM_TEST
// Test runs only (KILIM_QUIET=1): no window that browser process pid makes by itself is seen from now on.
// Called on the window's thread.
void keep_off_displays(DWORD pid);
#endif
