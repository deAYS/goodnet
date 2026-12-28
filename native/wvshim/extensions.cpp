// Browser extensions of the normal profile. Calls run on the thread that made the environment, answers come by its loop.
// A second remove of an ID is refused while the first has not answered.

#define WVSHIM_BUILD
#include "wvshim.h"
#include "env_internal.h"

#include <windows.h>
#include <objbase.h>
#include <wrl.h>
#include <WebView2.h>

#include <functional>
#include <memory>
#include <set>
#include <string>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

// The removes that have not answered yet, by ID. Only the UI thread touches it.
std::set<std::wstring>& pending_removes() {
    static std::set<std::wstring> ids;
    return ids;
}

std::wstring wide_of(const uint16_t* text) {
    return text ? std::wstring(reinterpret_cast<const wchar_t*>(text)) : std::wstring();
}

// A string the engine gave: copied, and freed. Empty for null.
std::wstring take(LPWSTR text) {
    if (!text) return std::wstring();
    std::wstring out(text);
    CoTaskMemFree(text);
    return out;
}

std::wstring id_of(ICoreWebView2BrowserExtension* ext) {
    LPWSTR text = nullptr;
    ext->get_Id(&text);
    return take(text);
}

std::wstring name_of(ICoreWebView2BrowserExtension* ext) {
    LPWSTR text = nullptr;
    ext->get_Name(&text);
    return take(text);
}

// The profile for the extension calls; E_NOINTERFACE when the engine is too old, E_INVALIDARG without a profile.
HRESULT as_profile7(ICoreWebView2Profile* raw, ComPtr<ICoreWebView2Profile7>& out) {
    if (!raw) return E_INVALIDARG;
    return raw->QueryInterface(IID_PPV_ARGS(&out));
}

// The profile for an extension call. A private or agent environment gives fn none, so nothing reaches the engine.
void extension_profile(wv_env* env, std::function<void(ICoreWebView2Profile*)> fn) {
    bool normal = env_takes_extensions(env);
    env_profile(env, [normal, fn](ICoreWebView2Profile* raw) { fn(normal ? raw : nullptr); });
}

// The extension with this ID, or null. The result is the first failure met.
HRESULT find_in(ICoreWebView2BrowserExtensionList* list, const std::wstring& id, ComPtr<ICoreWebView2BrowserExtension>& out) {
    UINT32 count = 0;
    HRESULT hr = list->get_Count(&count);
    if (FAILED(hr)) return hr;
    for (UINT32 i = 0; i < count; i++) {
        ComPtr<ICoreWebView2BrowserExtension> ext;
        hr = list->GetValueAtIndex(i, &ext);
        if (FAILED(hr)) return hr;
        if (ext && id_of(ext.Get()) == id) {
            out = ext;
            return S_OK;
        }
    }
    return S_OK;
}

// What an extension popup view needs when it is ready: its address and the caller's callback.
struct PopupReady {
    std::wstring url;
    wv_view_ready_fn cb;
    void* user;
};

// The filter that keeps the popup under its extension's root is set first; a view that cannot take it goes nowhere.
void popup_ready(void* user, wv_view* view, int32_t hr) {
    std::unique_ptr<PopupReady> ready(static_cast<PopupReady*>(user));
    const uint16_t* url = reinterpret_cast<const uint16_t*>(ready->url.c_str());
    if (view && SUCCEEDED(hr) && SUCCEEDED(wv_view_set_popup_filter(view, url))) {
        wv_view_allow_extension(view, url);
        wv_view_navigate(view, url);
    }
    ready->cb(ready->user, view, hr);
}

}  // namespace

extern "C" {

int32_t wv_ext_add(wv_env* env, const uint16_t* folder, wv_ext_add_fn cb, void* user) {
    if (!cb || !folder || !env_takes_extensions(env)) return E_INVALIDARG;
    auto alive = env_alive(env);
    if (!*alive) return E_INVALIDARG;
    std::wstring path = wide_of(folder);
    auto answer = [cb, user, alive](std::wstring id, HRESULT hr) {
        post_later([cb, user, alive, id, hr] {
            if (*alive) cb(user, reinterpret_cast<const uint16_t*>(id.c_str()), hr);
        });
    };
    extension_profile(env, [path, answer](ICoreWebView2Profile* raw) {
        ComPtr<ICoreWebView2Profile7> profile;
        HRESULT hr = as_profile7(raw, profile);
        if (FAILED(hr)) {
            answer(std::wstring(), hr);
            return;
        }
        hr = profile->AddBrowserExtension(path.c_str(), Callback<ICoreWebView2ProfileAddBrowserExtensionCompletedHandler>(
            [answer](HRESULT result, ICoreWebView2BrowserExtension* ext) -> HRESULT {
                answer(ext ? id_of(ext) : std::wstring(), result);
                return S_OK;
            }).Get());
        if (FAILED(hr)) answer(std::wstring(), hr);
    });
    return S_OK;
}

int32_t wv_ext_list(wv_env* env, wv_ext_list_fn cb, void* user) {
    if (!cb || !env_takes_extensions(env)) return E_INVALIDARG;
    auto alive = env_alive(env);
    if (!*alive) return E_INVALIDARG;
    auto entry = [cb, user, alive](std::wstring id, std::wstring name, bool enabled) {
        post_later([cb, user, alive, id, name, enabled] {
            if (*alive) cb(user, 0, reinterpret_cast<const uint16_t*>(id.c_str()), reinterpret_cast<const uint16_t*>(name.c_str()), enabled ? 1 : 0);
        });
    };
    auto end = [cb, user, alive](HRESULT hr) {
        post_later([cb, user, alive, hr] {
            if (*alive) cb(user, 1, nullptr, nullptr, hr);
        });
    };
    extension_profile(env, [entry, end](ICoreWebView2Profile* raw) {
        ComPtr<ICoreWebView2Profile7> profile;
        HRESULT hr = as_profile7(raw, profile);
        if (FAILED(hr)) {
            end(hr);
            return;
        }
        hr = profile->GetBrowserExtensions(Callback<ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler>(
            [entry, end](HRESULT result, ICoreWebView2BrowserExtensionList* list) -> HRESULT {
                if (FAILED(result) || !list) {
                    end(FAILED(result) ? result : E_POINTER);
                    return S_OK;
                }
                UINT32 count = 0;
                HRESULT hc = list->get_Count(&count);
                for (UINT32 i = 0; SUCCEEDED(hc) && i < count; i++) {
                    ComPtr<ICoreWebView2BrowserExtension> ext;
                    hc = list->GetValueAtIndex(i, &ext);
                    if (FAILED(hc) || !ext) continue;
                    BOOL on = FALSE;
                    ext->get_IsEnabled(&on);
                    entry(id_of(ext.Get()), name_of(ext.Get()), on != FALSE);
                }
                end(hc);
                return S_OK;
            }).Get());
        if (FAILED(hr)) end(hr);
    });
    return S_OK;
}

int32_t wv_ext_popup_view(wv_env* env, void* parent_hwnd, const uint16_t* url, wv_event_fn events, void* events_user, wv_view_ready_fn cb, void* user) {
    if (!url || !cb || !env_takes_extensions(env)) return E_INVALIDARG;
    auto* ready = new PopupReady{wide_of(url), cb, user};
    HRESULT hr = wv_view_create(env, parent_hwnd, events, events_user, popup_ready, ready);
    if (FAILED(hr)) delete ready;
    return hr;
}

int32_t wv_ext_remove(wv_env* env, const uint16_t* id, wv_ext_remove_fn cb, void* user) {
    if (!cb || !id || !env_takes_extensions(env)) return E_INVALIDARG;
    auto alive = env_alive(env);
    if (!*alive) return E_INVALIDARG;
    std::wstring ext_id_text = wide_of(id);
    auto& pending = pending_removes();
    if (pending.count(ext_id_text)) return E_PENDING;
    pending.insert(ext_id_text);
    auto finish = [cb, user, alive, ext_id_text](HRESULT hr) {
        pending_removes().erase(ext_id_text);
        post_later([cb, user, alive, hr] {
            if (*alive) cb(user, hr);
        });
    };
    extension_profile(env, [ext_id_text, finish](ICoreWebView2Profile* raw) {
        ComPtr<ICoreWebView2Profile7> profile;
        HRESULT hr = as_profile7(raw, profile);
        if (FAILED(hr)) {
            finish(hr);
            return;
        }
        hr = profile->GetBrowserExtensions(Callback<ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler>(
            [ext_id_text, finish](HRESULT result, ICoreWebView2BrowserExtensionList* list) -> HRESULT {
                if (FAILED(result) || !list) {
                    finish(FAILED(result) ? result : E_POINTER);
                    return S_OK;
                }
                ComPtr<ICoreWebView2BrowserExtension> found;
                HRESULT hf = find_in(list, ext_id_text, found);
                if (FAILED(hf)) {
                    finish(hf);
                    return S_OK;
                }
                if (!found) {
                    finish(S_FALSE);
                    return S_OK;
                }
                HRESULT rm = found->Remove(Callback<ICoreWebView2BrowserExtensionRemoveCompletedHandler>(
                    [finish](HRESULT removed) -> HRESULT {
                        finish(removed);
                        return S_OK;
                    }).Get());
                if (FAILED(rm)) finish(rm);
                return S_OK;
            }).Get());
        if (FAILED(hr)) finish(hr);
    });
    return S_OK;
}

}  // extern "C"
