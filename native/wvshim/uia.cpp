// What a screen reader hears of goodnet's own frame: a UI Automation provider over a list of nodes that the window
// gives when it is asked (WV_UI_ASK, answered with wv_ui_tree before it returns). The page inside is a window of the
// engine's and speaks for itself. Everything here runs on the thread of the window: Windows brings the calls of the
// screen reader there through its message loop (ProviderOptions_UseComThreading).
#define WVSHIM_BUILD
#include "wvshim.h"

#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>
#include <wrl.h>

#include <map>
#include <string>
#include <vector>
#ifdef WVSHIM_TEST
#include <atomic>
#include <mutex>
#include <thread>
#endif

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::MakeAndInitialize;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

namespace {

struct Node {
    int32_t id = 0;
    int32_t parent = -1;  // the index of its parent, -1: the window
    int32_t role = 0;
    int32_t flags = 0;
    HWND at = nullptr;  // the window whose client area the rect is in
    int32_t x = 0, y = 0, w = 0, h = 0;
    std::wstring name, value;
};

// The nodes of each window with a provider, and when they were given.
struct Tree {
    std::vector<Node> nodes;
    ULONGLONG when = 0;
};
std::map<HWND, Tree> trees;

// A list this old is asked for again before it is read.
const ULONGLONG FRESH_MS = 50;

Tree* tree_of(HWND hwnd) {
    auto it = trees.find(hwnd);
    if (it == trees.end()) return nullptr;
    if (it->second.when == 0 || GetTickCount64() - it->second.when > FRESH_MS) {
        SendMessageW(hwnd, WV_UI_ASK, 0, 0);
        it = trees.find(hwnd);
        if (it == trees.end()) return nullptr;
        it->second.when = GetTickCount64();
    }
    return &it->second;
}

int find(const Tree& t, int32_t id) {
    for (size_t i = 0; i < t.nodes.size(); i++) {
        if (t.nodes[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool screen_rect(const Node& n, UiaRect* out) {
    POINT p{0, 0};
    if (!ClientToScreen(n.at, &p)) return false;
    *out = {static_cast<double>(p.x + n.x), static_cast<double>(p.y + n.y), static_cast<double>(n.w), static_cast<double>(n.h)};
    return true;
}

// One node by its id, or the window itself (id 0). It holds no data: a node that is gone answers so.
class Provider : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple, IRawElementProviderFragment,
                                     IRawElementProviderFragmentRoot, IInvokeProvider, ISelectionItemProvider, IToggleProvider, IValueProvider> {
public:
    HRESULT RuntimeClassInitialize(HWND hwnd, int32_t id) {
        hwnd_ = hwnd;
        id_ = id;
        return S_OK;
    }

    // --- IRawElementProviderSimple ---
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* v) override {
        *v = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID id, IUnknown** v) override {
        *v = nullptr;
        const Node* n = node();
        if (!n) return id_ == 0 ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
        IUnknown* p = nullptr;
        if (id == UIA_InvokePatternId && (n->flags & WV_UI_PRESS)) p = static_cast<IInvokeProvider*>(this);
        if (id == UIA_SelectionItemPatternId && (n->flags & WV_UI_CHOICE)) p = static_cast<ISelectionItemProvider*>(this);
        if (id == UIA_TogglePatternId && (n->flags & WV_UI_TOGGLE)) p = static_cast<IToggleProvider*>(this);
        if (id == UIA_ValuePatternId && (n->flags & WV_UI_VALUE)) p = static_cast<IValueProvider*>(this);
        if (p) p->AddRef();
        *v = p;
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID id, VARIANT* v) override {
        VariantInit(v);
        if (id_ == 0) return S_OK;  // the window's own answers stand
        const Node* n = node();
        if (!n) return UIA_E_ELEMENTNOTAVAILABLE;
        auto flag = [&](int32_t bit) {
            v->vt = VT_BOOL;
            v->boolVal = (n->flags & bit) ? VARIANT_TRUE : VARIANT_FALSE;
        };
        switch (id) {
        case UIA_ControlTypePropertyId:
            v->vt = VT_I4;
            v->lVal = n->role;
            break;
        case UIA_NamePropertyId:
            v->vt = VT_BSTR;
            v->bstrVal = SysAllocStringLen(n->name.data(), static_cast<UINT>(n->name.size()));
            if (!v->bstrVal) return E_OUTOFMEMORY;
            break;
        case UIA_IsEnabledPropertyId: flag(WV_UI_ENABLED); break;
        case UIA_IsKeyboardFocusablePropertyId: flag(WV_UI_FOCUSABLE); break;
        case UIA_HasKeyboardFocusPropertyId: flag(WV_UI_FOCUSED); break;
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:
            v->vt = VT_BOOL;
            v->boolVal = VARIANT_TRUE;
            break;
        default: break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** v) override {
        *v = nullptr;
        return id_ == 0 ? UiaHostProviderFromHwnd(hwnd_, v) : S_OK;
    }

    // --- IRawElementProviderFragment ---
    IFACEMETHODIMP Navigate(NavigateDirection d, IRawElementProviderFragment** v) override {
        *v = nullptr;
        Tree* t = tree_of(hwnd_);
        if (!t) return UIA_E_ELEMENTNOTAVAILABLE;
        int me = id_ == 0 ? -1 : find(*t, id_);
        if (id_ != 0 && me < 0) return UIA_E_ELEMENTNOTAVAILABLE;
        int count = static_cast<int>(t->nodes.size());
        if (d == NavigateDirection_Parent) {
            if (me < 0) return S_OK;
            int up = t->nodes[me].parent;
            return make(up < 0 ? 0 : t->nodes[up].id, v);
        }
        bool down = d == NavigateDirection_FirstChild || d == NavigateDirection_LastChild;
        if (!down && me < 0) return S_OK;
        int parent = down ? me : t->nodes[me].parent;
        bool back = d == NavigateDirection_LastChild || d == NavigateDirection_PreviousSibling;
        int i = down ? (back ? count - 1 : 0) : (back ? me - 1 : me + 1);
        for (; i >= 0 && i < count; i += back ? -1 : 1) {
            if (t->nodes[i].parent == parent) return make(t->nodes[i].id, v);
        }
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** v) override {
        *v = nullptr;
        if (id_ == 0) return S_OK;
        int ids[] = {UiaAppendRuntimeId, id_};
        SAFEARRAY* a = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!a) return E_OUTOFMEMORY;
        for (LONG i = 0; i < 2; i++) SafeArrayPutElement(a, &i, &ids[i]);
        *v = a;
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* v) override {
        *v = {};
        const Node* n = node();
        if (!n) return id_ == 0 ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
        screen_rect(*n, v);
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** v) override {
        *v = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override { return act(0); }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** v) override {
        *v = nullptr;
        ComPtr<Provider> p;
        HRESULT hr = MakeAndInitialize<Provider>(&p, hwnd_, 0);
        if (FAILED(hr)) return hr;
        *v = p.Detach();
        return S_OK;
    }

    // --- IRawElementProviderFragmentRoot ---
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** v) override {
        *v = nullptr;
        Tree* t = tree_of(hwnd_);
        if (!t) return S_OK;
        // The last one drawn there is the one on top.
        for (size_t i = t->nodes.size(); i-- > 0;) {
            UiaRect r{};
            if (screen_rect(t->nodes[i], &r) && x >= r.left && x < r.left + r.width && y >= r.top && y < r.top + r.height) return make(t->nodes[i].id, v);
        }
        return S_OK;
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** v) override {
        *v = nullptr;
        Tree* t = tree_of(hwnd_);
        if (!t) return S_OK;
        for (const Node& n : t->nodes) {
            if (n.flags & WV_UI_FOCUSED) return make(n.id, v);
        }
        return S_OK;
    }

    // --- the patterns ---
    IFACEMETHODIMP Invoke() override { return act(1); }
    IFACEMETHODIMP Select() override { return act(1); }
    IFACEMETHODIMP AddToSelection() override { return act(1); }
    IFACEMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_IsSelected(BOOL* v) override {
        const Node* n = node();
        *v = n && (n->flags & WV_UI_ON) ? TRUE : FALSE;
        return n ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** v) override {
        *v = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP Toggle() override { return act(1); }
    IFACEMETHODIMP get_ToggleState(ToggleState* v) override {
        const Node* n = node();
        *v = n && (n->flags & WV_UI_ON) ? ToggleState_On : ToggleState_Off;
        return n ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    IFACEMETHODIMP SetValue(LPCWSTR) override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_Value(BSTR* v) override {
        *v = nullptr;
        const Node* n = node();
        if (!n) return UIA_E_ELEMENTNOTAVAILABLE;
        *v = SysAllocStringLen(n->value.data(), static_cast<UINT>(n->value.size()));
        return *v ? S_OK : E_OUTOFMEMORY;
    }
    IFACEMETHODIMP get_IsReadOnly(BOOL* v) override {
        *v = TRUE;
        return S_OK;
    }

private:
    HWND hwnd_ = nullptr;
    int32_t id_ = 0;

    const Node* node() {
        if (id_ == 0) return nullptr;
        Tree* t = tree_of(hwnd_);
        int i = t ? find(*t, id_) : -1;
        return i < 0 ? nullptr : &t->nodes[i];
    }
    HRESULT make(int32_t id, IRawElementProviderFragment** v) {
        ComPtr<Provider> p;
        HRESULT hr = MakeAndInitialize<Provider>(&p, hwnd_, id);
        if (FAILED(hr)) return hr;
        *v = p.Detach();
        return S_OK;
    }
    // The window does it once this call has returned: what it opens may wait for the user.
    HRESULT act(LPARAM what) {
        const Node* n = node();
        if (!n) return id_ == 0 ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
        if (what == 1 && !(n->flags & WV_UI_ENABLED)) return UIA_E_ELEMENTNOTENABLED;
        PostMessageW(hwnd_, WV_UI_ACT, static_cast<WPARAM>(id_), what);
        return S_OK;
    }
};

using RaiseNotification = HRESULT(WINAPI*)(IRawElementProviderSimple*, NotificationKind, NotificationProcessing, BSTR, BSTR);

}  // namespace

extern "C" {

int64_t wv_ui_object(void* hwnd, uint64_t wp, int64_t lp) {
    if (static_cast<LONG>(lp) != static_cast<LONG>(UiaRootObjectId)) return -1;
    HWND h = static_cast<HWND>(hwnd);
    trees[h];
    ComPtr<Provider> p;
    if (FAILED(MakeAndInitialize<Provider>(&p, h, 0))) return -1;
    return UiaReturnRawElementProvider(h, static_cast<WPARAM>(wp), static_cast<LPARAM>(lp), p.Get());
}

int32_t wv_ui_tree(void* hwnd, const uint8_t* data, int32_t length) {
    auto it = trees.find(static_cast<HWND>(hwnd));
    if (it == trees.end() || !data || length < 0) return E_INVALIDARG;
    std::vector<Node> nodes;
    const uint8_t* p = data;
    const uint8_t* end = data + length;
    auto word = [&](void* to, size_t n) {
        if (static_cast<size_t>(end - p) < n) return false;
        memcpy(to, p, n);
        p += n;
        return true;
    };
    auto text = [&](std::wstring& to) {
        int32_t n = 0;
        if (!word(&n, 4) || n < 0 || (end - p) / 2 < n) return false;
        to.resize(static_cast<size_t>(n));
        return n == 0 || word(&to[0], static_cast<size_t>(n) * 2);
    };
    while (p < end) {
        Node n;
        uint64_t at = 0;
        if (!word(&n.id, 4) || !word(&n.parent, 4) || !word(&n.role, 4) || !word(&n.flags, 4) || !word(&at, 8)) return E_INVALIDARG;
        if (!word(&n.x, 4) || !word(&n.y, 4) || !word(&n.w, 4) || !word(&n.h, 4) || !text(n.name) || !text(n.value)) return E_INVALIDARG;
        if (n.parent >= static_cast<int32_t>(nodes.size())) return E_INVALIDARG;
        n.at = reinterpret_cast<HWND>(static_cast<uintptr_t>(at));
        nodes.push_back(std::move(n));
    }
    it->second.nodes = std::move(nodes);
    return S_OK;
}

int32_t wv_ui_heard(void* hwnd) {
    return trees.count(static_cast<HWND>(hwnd)) && UiaClientsAreListening() ? 1 : 0;
}

void wv_ui_focus(void* hwnd, int32_t id) {
    ComPtr<Provider> p;
    if (SUCCEEDED(MakeAndInitialize<Provider>(&p, static_cast<HWND>(hwnd), id))) UiaRaiseAutomationEvent(p.Get(), UIA_AutomationFocusChangedEventId);
}

void wv_ui_say(void* hwnd, const uint16_t* text) {
    // Since Windows 10 1709.
    static RaiseNotification raise = reinterpret_cast<RaiseNotification>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"uiautomationcore.dll"), "UiaRaiseNotificationEvent")));
    if (!raise || !text) return;
    ComPtr<Provider> p;
    if (FAILED(MakeAndInitialize<Provider>(&p, static_cast<HWND>(hwnd), 0))) return;
    BSTR said = SysAllocString(reinterpret_cast<const wchar_t*>(text));
    BSTR kind = SysAllocString(L"goodnet");
    raise(p.Get(), NotificationKind_Other, NotificationProcessing_All, said, kind);
    SysFreeString(said);
    SysFreeString(kind);
}

void wv_ui_gone(void* hwnd) {
    HWND h = static_cast<HWND>(hwnd);
    if (trees.erase(h)) UiaReturnRawElementProvider(h, 0, 0, nullptr);
}

#ifdef WVSHIM_TEST

// A screen reader of the tests' own, on a thread of its own as a real one is in its own process.
namespace {
std::atomic<int> walk_done{0};
std::wstring walked;

void walk(IUIAutomationTreeWalker* w, IUIAutomationElement* e, int depth, const std::wstring& press, std::wstring& out) {
    if (depth > 12) return;
    ComPtr<IUIAutomationElement> c;
    w->GetFirstChildElement(e, &c);
    while (c) {
        CONTROLTYPEID type = 0;
        BSTR name = nullptr;
        BOOL enabled = FALSE, focused = FALSE;
        RECT r{};
        c->get_CurrentControlType(&type);
        c->get_CurrentName(&name);
        c->get_CurrentIsEnabled(&enabled);
        c->get_CurrentHasKeyboardFocus(&focused);
        c->get_CurrentBoundingRectangle(&r);
        std::wstring called = name ? name : L"";
        SysFreeString(name);
        UIA_HWND native = nullptr;
        c->get_CurrentNativeWindowHandle(&native);
        if (native) {  // the engine's window: it speaks for itself
            ComPtr<IUIAutomationElement> next;
            w->GetNextSiblingElement(c.Get(), &next);
            c = next;
            continue;
        }
        out += std::wstring(static_cast<size_t>(depth), L' ') + std::to_wstring(type) + L"|" + called + L"|";
        if (!enabled) out += L"off ";
        if (focused) out += L"focus ";
        ComPtr<IUIAutomationSelectionItemPattern> sel;
        if (SUCCEEDED(c->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&sel))) && sel) {
            BOOL on = FALSE;
            sel->get_CurrentIsSelected(&on);
            if (on) out += L"chosen ";
        }
        ComPtr<IUIAutomationTogglePattern> tog;
        if (SUCCEEDED(c->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&tog))) && tog) {
            ToggleState s = ToggleState_Off;
            tog->get_CurrentToggleState(&s);
            out += s == ToggleState_On ? L"ticked " : L"unticked ";
        }
        ComPtr<IUIAutomationValuePattern> val;
        if (SUCCEEDED(c->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&val))) && val) {
            BSTR b = nullptr;
            val->get_CurrentValue(&b);
            out += L"=" + std::wstring(b ? b : L"");
            SysFreeString(b);
        }
        out += r.right > r.left && r.bottom > r.top ? L"\n" : L" nowhere\n";
        if (!press.empty() && called == press) {
            ComPtr<IUIAutomationInvokePattern> inv;
            if (SUCCEEDED(c->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&inv))) && inv) inv->Invoke();
        }
        walk(w, c.Get(), depth + 1, press, out);
        ComPtr<IUIAutomationElement> next;
        w->GetNextSiblingElement(c.Get(), &next);
        c = next;
    }
}
}  // namespace

// Begins a walk of the window's tree; a node called press is pressed on the way ("": none).
void wv_ui_test_walk(void* hwnd, const uint16_t* press) {
    walk_done = 0;
    std::wstring name = press ? reinterpret_cast<const wchar_t*>(press) : L"";
    std::thread([hwnd, name] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::wstring out;
        {
            ComPtr<IUIAutomation> a;
            ComPtr<IUIAutomationElement> e;
            ComPtr<IUIAutomationTreeWalker> w;
            if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&a))) &&
                SUCCEEDED(a->ElementFromHandle(hwnd, &e)) && SUCCEEDED(a->get_RawViewWalker(&w))) {
                walk(w.Get(), e.Get(), 0, name, out);
            }
        }
        walked = out;
        CoUninitialize();
        walk_done = 1;
    }).detach();
}

// What the listener was told, a line for each: "said " and the words read out, "focus " and the name.
namespace {
std::mutex told_mu;
std::wstring told;
std::atomic<int> listening{0};

void add_told(const wchar_t* what, BSTR words) {
    std::lock_guard<std::mutex> lk(told_mu);
    told += std::wstring(what) + (words ? words : L"") + L"\n";
}

class Listener : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IUIAutomationNotificationEventHandler, IUIAutomationFocusChangedEventHandler> {
public:
    IFACEMETHODIMP HandleNotificationEvent(IUIAutomationElement*, NotificationKind, NotificationProcessing, BSTR words, BSTR) override {
        add_told(L"said ", words);
        return S_OK;
    }
    IFACEMETHODIMP HandleFocusChangedEvent(IUIAutomationElement* e) override {
        int pid = 0;
        e->get_CurrentProcessId(&pid);
        if (static_cast<DWORD>(pid) != GetCurrentProcessId()) return S_OK;
        BSTR name = nullptr;
        e->get_CurrentName(&name);
        add_told(L"focus ", name);
        SysFreeString(name);
        return S_OK;
    }
};
}  // namespace

// Listens to the window until the process ends; wv_ui_test_told gives 0 units until it does.
void wv_ui_test_listen(void* hwnd) {
    std::thread([hwnd] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ComPtr<IUIAutomation> a;
        ComPtr<IUIAutomation5> a5;
        ComPtr<IUIAutomationElement> e;
        ComPtr<Listener> l = Microsoft::WRL::Make<Listener>();
        if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&a))) && SUCCEEDED(a.As(&a5)) &&
            SUCCEEDED(a->ElementFromHandle(hwnd, &e)) &&
            SUCCEEDED(a5->AddNotificationEventHandler(e.Get(), TreeScope_Subtree, nullptr, l.Get())) &&
            SUCCEEDED(a5->AddFocusChangedEventHandler(nullptr, l.Get()))) {
            listening = 1;
        }
        Sleep(INFINITE);
    }).detach();
}

int32_t wv_ui_test_told(uint16_t* out, int32_t capacity) {
    if (!listening) return -1;
    std::lock_guard<std::mutex> lk(told_mu);
    int32_t n = static_cast<int32_t>(told.size());
    if (out && capacity > n) memcpy(out, told.c_str(), (static_cast<size_t>(n) + 1) * 2);
    return n;
}

// The lines of the walk, once it is over: their length, -1 while it runs.
int32_t wv_ui_test_walked(uint16_t* out, int32_t capacity) {
    if (!walk_done) return -1;
    int32_t n = static_cast<int32_t>(walked.size());
    if (out && capacity > n) memcpy(out, walked.c_str(), (static_cast<size_t>(n) + 1) * 2);
    return n;
}

#endif

}  // extern "C"
