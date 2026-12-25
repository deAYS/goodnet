// Internal to wvshim: what store.cpp and wvshim.cpp share.
#ifndef WVSHIM_STORE_H
#define WVSHIM_STORE_H

#include <windows.h>

// The message the poster window runs a posted std::function<void()> with (the lParam owns it).
constexpr UINT WM_WV_CALL = WM_APP + 1;

// Makes the poster window of the calling thread when it is not there; the window's handle.
HRESULT store_thread_setup(HWND* poster);

#endif
