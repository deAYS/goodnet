// Internal: what store.cpp and wvshim.cpp share.
#ifndef WVSHIM_STORE_H
#define WVSHIM_STORE_H

#include <windows.h>

// The message that makes the poster window run a posted std::function<void()>; the lParam owns it.
constexpr UINT WM_WV_CALL = WM_APP + 1;

// Makes the calling thread's poster window when there is none, and gives its handle.
HRESULT store_thread_setup(HWND* poster);

#endif
