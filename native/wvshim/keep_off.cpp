// Keeps the windows the page engine makes by itself off the user's displays while the tests run: a video's picture, the
// window about a file that may be harmful, the box that asks to save a password, a list a page's field opens. goodnet's own
// windows stand off the screen in quiet mode, but the engine puts such a window on the nearest display. Only in the tests'
// build and with KILIM_QUIET=1.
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

// Without asking the window first (SWP_NOSENDCHANGING) it is away at once. Its thread is only told afterwards, and may take
// a while to listen: it is still making the window.
DWORD WINAPI move_away(void* w) {
    if (on_display(static_cast<HWND>(w))) {
        SetWindowPos(static_cast<HWND>(w), nullptr, AWAY, AWAY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }
    return 0;
}

bool alone(HWND w) { return GetAncestor(w, GA_ROOT) == w; }

// A page's own window stands alone too as the engine makes it, and goes into goodnet's a moment later: it is seen again then,
// or no test could look at a page.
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

// On a thread of its own, as each of these waits for the window's thread, and before anything else: the tests run below the
// user's programs, and a window is made and shown within a few milliseconds.
void at_once(LPTHREAD_START_ROUTINE step, HWND w) {
    HANDLE t = CreateThread(nullptr, 0, step, w, CREATE_SUSPENDED, nullptr);
    if (!t) return;
    SetThreadPriority(t, THREAD_PRIORITY_TIME_CRITICAL);
    ResumeThread(t);
    CloseHandle(t);
}

// A window that was only just made: the engine gives it its place and shows it within a millisecond, sooner than an event tells
// of that. So it is looked at without a pause until it is shown, or for long enough that it will not be soon.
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

// The window stays what it was, as large, shown and on top. It goes from any display as soon as it is put on one, and is
// see-through as well, for the moment in between.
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
    // Those that were there before the hook.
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
