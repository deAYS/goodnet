// Whether anyone can see a window (wvshim.h, wv_window_covered). The engine knows of a minimized window by itself, not of one
// that other windows cover or that is on another virtual desktop.
#define WVSHIM_BUILD
#include "wvshim.h"

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <map>
#include <vector>

namespace {

// A window goodnet wants to hear about again (wv_covered_watch).
struct Watch {
    UINT message = 0;
    // The message is on its way: more of them would say the same.
    bool told = false;
    std::vector<HWINEVENTHOOK> hooks;
    // The programs whose windows cover it, and the hooks for where those go.
    std::vector<DWORD> above;
    std::vector<HWINEVENTHOOK> moves;
};
thread_local std::map<HWND, Watch> watches;

void unhook(std::vector<HWINEVENTHOOK>& hooks) {
    for (HWINEVENTHOOK h : hooks) UnhookWinEvent(h);
    hooks.clear();
}

void CALLBACK heard(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!window || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (event != EVENT_OBJECT_DESTROY && GetAncestor(window, GA_PARENT) != GetDesktopWindow()) return;
    for (auto& [h, w] : watches) {
        if (!w.told) w.told = PostMessageW(h, w.message, 0, 0) != 0;
    }
}

RECT place_of(HWND h) {
    RECT r{};
    // Without the unseen border a window is sized by.
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
    return r;
}

bool cloaked(HWND h) {
    DWORD on = 0;
    return SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &on, sizeof on)) && on != 0;
}

// Whether nothing can be seen through the window. When in doubt, something can.
bool opaque(HWND h) {
    if (!IsWindowVisible(h) || IsIconic(h) || cloaked(h)) return false;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & WS_EX_TRANSPARENT) return false;
    // Drawn by its program alone, so nobody knows how solid it is. goodnet's own windows are, but on Acrylic (below).
    DWORD pid = 0;
    if (ex & WS_EX_NOREDIRECTIONBITMAP && (!GetWindowThreadProcessId(h, &pid) || pid != GetCurrentProcessId())) return false;
    if (ex & WS_EX_LAYERED) {
        BYTE alpha = 0;
        DWORD flags = 0;
        if (!GetLayeredWindowAttributes(h, nullptr, &alpha, &flags) || flags & LWA_COLORKEY || (flags & LWA_ALPHA && alpha < 255)) return false;
    }
    const DWORD BACKDROP = 38, ACRYLIC = 3;
    DWORD backdrop = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, BACKDROP, &backdrop, sizeof backdrop)) && backdrop == ACRYLIC) return false;
    RECT box;
    int shape = GetWindowRgnBox(h, &box);
    return shape == ERROR || shape == SIMPLEREGION;
}

struct Look {
    HWND self;
    HRGN left;
    bool covered = false;
    std::vector<DWORD> above;
};

BOOL CALLBACK next_window(HWND h, LPARAM data) {
    Look& look = *reinterpret_cast<Look*>(data);
    if (h == look.self) return FALSE;
    if (!opaque(h)) return TRUE;
    RECT r = place_of(h);
    HRGN over = CreateRectRgnIndirect(&r);
    // Which programs to watch: the ones that hide a part of it.
    HRGN both = CreateRectRgn(0, 0, 0, 0);
    if (CombineRgn(both, look.left, over, RGN_AND) != NULLREGION) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (std::find(look.above.begin(), look.above.end(), pid) == look.above.end()) look.above.push_back(pid);
    }
    look.covered = CombineRgn(look.left, look.left, over, RGN_DIFF) == NULLREGION;
    DeleteObject(both);
    DeleteObject(over);
    return look.covered ? FALSE : TRUE;
}

BOOL CALLBACK add_monitor(HMONITOR, HDC, LPRECT r, LPARAM data) {
    HRGN all = reinterpret_cast<HRGN>(data), one = CreateRectRgnIndirect(r);
    CombineRgn(all, all, one, RGN_OR);
    DeleteObject(one);
    return TRUE;
}

}  // namespace

extern "C" {

int32_t wv_window_covered(void* hwnd) {
    HWND h = static_cast<HWND>(hwnd);
    if (!h || !IsWindow(h)) return 0;
    auto it = watches.find(h);
    if (it != watches.end()) it->second.told = false;
    if (cloaked(h)) return 1;
    RECT r = place_of(h);
    Look look{h, CreateRectRgnIndirect(&r)};
    // What stands beside every display is not seen; a window that is on none of them (a test's) counts as a whole.
    HRGN screens = CreateRectRgn(0, 0, 0, 0);
    EnumDisplayMonitors(nullptr, nullptr, add_monitor, reinterpret_cast<LPARAM>(screens));
    if (CombineRgn(screens, screens, look.left, RGN_AND) != NULLREGION) CombineRgn(look.left, screens, nullptr, RGN_COPY);
    DeleteObject(screens);
    EnumWindows(next_window, reinterpret_cast<LPARAM>(&look));
    DeleteObject(look.left);
    if (it != watches.end() && it->second.above != look.above) {
        Watch& w = it->second;
        w.above = look.above;
        unhook(w.moves);
        for (DWORD pid : w.above) {
            if (HWINEVENTHOOK k = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, heard, pid, 0, WINEVENT_OUTOFCONTEXT))
                w.moves.push_back(k);
        }
    }
    return look.covered ? 1 : 0;
}

void wv_covered_watch(void* hwnd, uint32_t message) {
    HWND h = static_cast<HWND>(hwnd);
    auto it = watches.find(h);
    if (it != watches.end()) {
        unhook(it->second.hooks);
        unhook(it->second.moves);
        watches.erase(it);
    }
    if (!message || !h || !IsWindow(h)) return;
    Watch& w = watches[h];
    w.message = message;
    const DWORD EVENTS[][2] = {{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND}, {EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND},
                               {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND}, {EVENT_OBJECT_DESTROY, EVENT_OBJECT_REORDER},
                               {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}};
    for (auto& e : EVENTS) {
        if (HWINEVENTHOOK k = SetWinEventHook(e[0], e[1], nullptr, heard, 0, 0, WINEVENT_OUTOFCONTEXT)) w.hooks.push_back(k);
    }
}

}  // extern "C"
