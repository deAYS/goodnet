// Test builds with KILIM_QUIET=1 only: keeps the engine's own windows (a video's picture, its boxes) off the displays.
// goodnet's windows stay off the screen by themselves, but the engine puts its own on the nearest display.
#include "keep_off.h"

#ifdef WVSHIM_TEST

#include <algorithm>
#include <mutex>
#include <set>
#include <thread>

namespace {

// The browser processes that are looked after now.
std::mutex kept_lock;
std::set<DWORD> kept;
// The windows that were made see-through.
std::mutex clear_lock;
std::set<HWND> cleared;

// Where nothing is ever shown (kilim's QUIET_ORIGIN).
const LONG AWAY = -32000;

bool on_display(HWND w) {
    RECT r{};
    return GetWindowRect(w, &r) && MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
}

bool seen_through(HWND w) {
    BYTE alpha = 255;
    DWORD flags = 0;
    return (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_LAYERED) && GetLayeredWindowAttributes(w, nullptr, &alpha, &flags) &&
           (flags & LWA_ALPHA) && alpha == 0;
}

// SWP_NOSENDCHANGING moves it at once, without waiting for its thread, which may still be making the window.
DWORD WINAPI move_away(void* w) {
    if (on_display(static_cast<HWND>(w))) {
        SetWindowPos(static_cast<HWND>(w), nullptr, AWAY, AWAY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }
    return 0;
}

bool alone(HWND w) { return GetAncestor(w, GA_ROOT) == w; }

// A page's own window also stands alone at first and joins goodnet's a moment later: it is made visible again then.
DWORD WINAPI see_again(void* p) {
    HWND w = static_cast<HWND>(p);
    std::lock_guard<std::mutex> lock(clear_lock);
    if (alone(w) || !cleared.erase(w)) return 0;
    SetWindowLongPtrW(w, GWL_EXSTYLE, GetWindowLongPtrW(w, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    return 0;
}

DWORD WINAPI see_through(void* p) {
    HWND w = static_cast<HWND>(p);
    {
        std::lock_guard<std::mutex> lock(clear_lock);
        if (!alone(w) || seen_through(w)) return 0;
        LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
        if (!(ex & WS_EX_LAYERED)) SetWindowLongPtrW(w, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA);
        cleared.insert(w);
    }
    // It may have gone into goodnet's meanwhile.
    if (!alone(w)) see_again(w);
    return 0;
}

// On a thread of its own, as each step waits for the window's thread, and at a high priority, as windows show within ms.
void at_once(LPTHREAD_START_ROUTINE step, HWND w) {
    HANDLE t = CreateThread(nullptr, 0, step, w, CREATE_SUSPENDED, nullptr);
    if (!t) return;
    SetThreadPriority(t, THREAD_PRIORITY_TIME_CRITICAL);
    ResumeThread(t);
    CloseHandle(t);
}

// The engine places and shows a new window within a millisecond, before any event tells of it.
// So a new one is polled without a pause for NEW_MS, or SHOWN_MS once it is shown.
const ULONGLONG NEW_MS = 400, SHOWN_MS = 50;

DWORD WINAPI follow_new(void* p) {
    HWND w = static_cast<HWND>(p);
    ULONGLONG end = GetTickCount64() + NEW_MS;
    bool shown = false, going = false;
    while (GetTickCount64() < end && IsWindow(w)) {
        bool there = on_display(w);
        if (there && !going) at_once(move_away, w);
        going = there;
        if (!shown && IsWindowVisible(w)) {
            shown = true;
            end = (std::min)(end, GetTickCount64() + SHOWN_MS);
        }
        SwitchToThread();
    }
    return 0;
}

// The window keeps its size and stays shown and on top. It is moved off any display and made see-through meanwhile.
void put_away(HWND w) {
    if (!alone(w)) {
        std::unique_lock<std::mutex> lock(clear_lock);
        bool ours = cleared.count(w) != 0;
        lock.unlock();
        if (ours) at_once(see_again, w);
        return;
    }
    if (on_display(w)) at_once(move_away, w);
    if (!seen_through(w)) at_once(see_through, w);
}

void CALLBACK seen(HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
    if (event == EVENT_OBJECT_DESTROY && object == OBJID_WINDOW) {
        std::lock_guard<std::mutex> lock(clear_lock);
        cleared.erase(w);
        return;
    }
    bool told = event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_OBJECT_PARENTCHANGE;
    if (!told || !w || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (event == EVENT_OBJECT_CREATE && alone(w)) at_once(follow_new, w);
    put_away(w);
}

void keep(DWORD pid, HANDLE engine) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_PARENTCHANGE, nullptr, seen, pid, 0, WINEVENT_OUTOFCONTEXT);
    // The windows that were there before the hook.
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        DWORD owner = 0;
        GetWindowThreadProcessId(w, &owner);
        if (owner == static_cast<DWORD>(p)) put_away(w);
        return TRUE;
    }, static_cast<LPARAM>(pid));
    MSG msg;
    while (hook && MsgWaitForMultipleObjects(1, &engine, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    if (hook) UnhookWinEvent(hook);
    CloseHandle(engine);
    std::lock_guard<std::mutex> lock(kept_lock);
    kept.erase(pid);
}

}  // namespace

void keep_off_displays(DWORD pid) {
    wchar_t quiet[4] = {};
    if (pid == 0 || GetEnvironmentVariableW(L"KILIM_QUIET", quiet, 4) != 1 || quiet[0] != L'1') return;
    std::lock_guard<std::mutex> lock(kept_lock);
    if (kept.count(pid)) return;
    HANDLE engine = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!engine) return;
    try {
        std::thread(keep, pid, engine).detach();
        kept.insert(pid);
    } catch (...) {
        CloseHandle(engine);
    }
}

#endif
