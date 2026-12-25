#include "picture.h"

#include <oleacc.h>
#include <wrl.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

struct PictureWatch {
    DWORD pid = 0;
    std::function<void()> back;
    std::atomic<bool> ended{false};
    std::atomic<DWORD> thread{0};
};

#ifdef WVSHIM_TEST
const wchar_t PICTURE_TEST_BUTTON[] = L"goodnet-test-back-button";
bool picture_test_enter = false;
#endif

// The names an engine that speaks English gives the buttons of the window's top row. In any other language the place tells:
// the row is Minimize, "Back to tab", Close, with Close in the corner, half a button from the edge (at the left end where
// the language runs from right to left), and each button a little further than its own width from the next.
bool picture_back_button(const wchar_t* name, const RECT& button, const RECT& window) {
    if (name && wcscmp(name, L"Back to tab") == 0) return true;
    if (name && (wcscmp(name, L"Close") == 0 || wcscmp(name, L"Minimize") == 0)) return false;
    LONG side = button.right - button.left;
    if (side <= 0 || button.top - window.top > side) return false;
    LONG gap = (std::min)(window.right - button.right, button.left - window.left);
    return gap > side && gap < side * 9 / 4;
}

HWND picture_window(DWORD pid) {
    struct Scan {
        DWORD pid;
        HWND found;
    } scan{pid, nullptr};
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        Scan* s = reinterpret_cast<Scan*>(p);
        DWORD owner = 0;
        wchar_t cls[32] = {};
        GetWindowThreadProcessId(w, &owner);
        // The engine's menus are kept on top too, but have no edge to change their size by.
        if (owner != s->pid || !IsWindowVisible(w) || !(GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) ||
            !(GetWindowLongPtrW(w, GWL_STYLE) & WS_THICKFRAME) || GetClassNameW(w, cls, 32) <= 0 ||
            wcscmp(cls, L"Chrome_WidgetWin_1") != 0) {
            return TRUE;
        }
        s->found = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&scan));
    return scan.found;
}

bool picture_moved(const RECT& first, const RECT& now) {
    auto far_off = [](LONG a, LONG b) { return a - b > 2 || b - a > 2; };
    bool start = far_off(first.left, now.left) || far_off(first.top, now.top);
    bool end = far_off(first.right, now.right) || far_off(first.bottom, now.bottom);
    double was = double(first.right - first.left) * (first.bottom - first.top);
    double is = double(now.right - now.left) * (now.bottom - now.top);
    return (start && end) || is > was * 1.05 || is < was * 0.95;
}

RECT picture_fit(const RECT& kept, SIZE now, const RECT& work) {
    double shape = double((std::max)(now.cx, 1L)) / (std::max)(now.cy, 1L);
    double w = std::sqrt(double(kept.right - kept.left) * (kept.bottom - kept.top) * shape);
    LONG room_w = work.right - work.left, room_h = work.bottom - work.top;
    w = (std::min)({w, double(room_w), room_h * shape});
    LONG cx = std::lround(w), cy = std::lround(w / shape);
    LONG x = kept.left - work.left <= work.right - kept.right ? kept.left : kept.right - cx;
    LONG y = kept.top - work.top <= work.bottom - kept.bottom ? kept.top : kept.bottom - cy;
    x = (std::max)(work.left, (std::min)(x, work.right - cx));
    y = (std::max)(work.top, (std::min)(y, work.bottom - cy));
    return {x, y, x + cx, y + cy};
}

namespace {

// A press closes the window as the button comes up: at once, or later with the pointer still on the button. A button that
// went down and was left again says nothing more, so a window that goes after this long was closed by something else.
const DWORD PRESS_MS = 1500;

struct Seen {
    HWND window = nullptr;
    bool back = false;
    DWORD at = 0;
    RECT place{};
};

struct Heard {
    DWORD event;
    HWND window;
    LONG child;
    DWORD at;
};

struct Watcher {
    PictureWatch* watch;
    // Asking for a button can let the next event in: they wait here and are taken in order.
    std::vector<Heard> heard;
    // The button last pressed, and the element that last got the keyboard.
    Seen pressed, focused;
};

thread_local Watcher* watcher = nullptr;

// A window of the engine's that is kept on top, as only a video's picture and the engine's menus are.
bool may_be_picture(HWND w) {
    wchar_t cls[32] = {};
    return GetAncestor(w, GA_ROOT) == w && (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) &&
           GetClassNameW(w, cls, 32) > 0 && wcscmp(cls, L"Chrome_WidgetWin_1") == 0;
}

// Only the older accessibility interface is asked, and only for the button of the event. The newer one (UI Automation) knows
// a button by its class, but the first question to it makes the engine keep an accessibility tree of every page it has open.
Seen look_at(const Heard& h) {
    Seen s;
    s.window = h.window;
    s.at = h.at;
#ifdef WVSHIM_TEST
    if (HANDLE button = GetPropW(h.window, PICTURE_TEST_BUTTON)) {
        s.back = h.child != 0 && static_cast<LONG>(reinterpret_cast<LONG_PTR>(button)) == h.child;
        return s;
    }
#endif
    // Child 0 is the window itself.
    if (h.child == 0) return s;
    ComPtr<IAccessible> element;
    VARIANT self{};
    if (FAILED(AccessibleObjectFromEvent(h.window, static_cast<DWORD>(OBJID_CLIENT), h.child, &element, &self)) || !element) return s;
    long x = 0, y = 0, cx = 0, cy = 0;
    BSTR name = nullptr;
    RECT window{};
    if (SUCCEEDED(element->accLocation(&x, &y, &cx, &cy, self)) && GetWindowRect(h.window, &window)) {
        element->get_accName(self, &name);
        s.place = {x, y, x + cx, y + cy};
        s.back = picture_back_button(name, s.place, window);
    }
    SysFreeString(name);
    VariantClear(&self);
    return s;
}

bool enter_down() {
#ifdef WVSHIM_TEST
    if (picture_test_enter) return true;
#endif
    return (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
}

// The window is hidden now: whether its "Back to tab" button did it. A press of the pointer, of a finger or of the space
// bar tells as it goes down; Enter works the button that has the keyboard at once, with no event of its own.
bool went_back(const Watcher& w, HWND window, DWORD now) {
    bool pressed = w.pressed.window == window;
    bool entered = w.focused.window == window && w.focused.back && enter_down();
    if (entered && (!pressed || static_cast<LONG>(w.focused.at - w.pressed.at) > 0)) return true;
    if (pressed && now - w.pressed.at <= PRESS_MS) return w.pressed.back;
    POINT p{};
    return pressed && w.pressed.back && GetPhysicalCursorPos(&p) && PtInRect(&w.pressed.place, p);
}

void take(Watcher& w, const Heard& h) {
    if (h.event == EVENT_OBJECT_HIDE) {
        if (w.pressed.window != h.window && w.focused.window != h.window) return;
        bool back = went_back(w, h.window, h.at);
        w.pressed = Seen{};
        w.focused = Seen{};
        if (back && !w.watch->ended) w.watch->back();
    } else if (h.event == EVENT_OBJECT_FOCUS) {
        w.focused = look_at(h);
    } else {
        w.pressed = look_at(h);
    }
}

void CALLBACK heard(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD at) {
    if (!watcher || !window) return;
    bool gone = event == EVENT_OBJECT_HIDE && object == OBJID_WINDOW;
    bool button = (event == EVENT_OBJECT_STATECHANGE || event == EVENT_OBJECT_FOCUS) && object == OBJID_CLIENT && may_be_picture(window);
    if (!gone && !button) return;
    watcher->heard.push_back({event, window, child, at});
    // An event is told inside the wait for a message and does not end it.
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

void watch_windows(std::shared_ptr<PictureWatch> watch) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Watcher w;
    w.watch = watch.get();
    MSG msg;
    // The thread has a message queue before anyone is told where to post.
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    watch->thread = GetCurrentThreadId();
    watcher = &w;
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_HIDE, EVENT_OBJECT_STATECHANGE, nullptr, heard, watch->pid, 0, WINEVENT_OUTOFCONTEXT);
    while (hook && !watch->ended && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        DispatchMessageW(&msg);
        while (!w.heard.empty() && !watch->ended) {
            Heard h = w.heard.front();
            w.heard.erase(w.heard.begin());
            take(w, h);
        }
    }
    if (hook) UnhookWinEvent(hook);
    watcher = nullptr;
    if (SUCCEEDED(com)) CoUninitialize();
}

}  // namespace

std::shared_ptr<PictureWatch> picture_watch(DWORD pid, std::function<void()> back) {
    auto watch = std::make_shared<PictureWatch>();
    watch->pid = pid;
    watch->back = std::move(back);
    try {
        std::thread(watch_windows, watch).detach();
    } catch (...) {
        return nullptr;
    }
    return watch;
}

void picture_unwatch(const std::shared_ptr<PictureWatch>& watch) {
    if (!watch) return;
    watch->ended = true;
    if (DWORD t = watch->thread) PostThreadMessageW(t, WM_NULL, 0, 0);
}
