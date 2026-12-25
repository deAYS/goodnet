#pragma once

#include <windows.h>

#ifdef WVSHIM_TEST
// Test runs only: from here on no window the browser process pid makes by itself is seen on a display (keep_off.cpp). Called
// on the window's thread; nothing without KILIM_QUIET=1.
void keep_off_displays(DWORD pid);
#endif
