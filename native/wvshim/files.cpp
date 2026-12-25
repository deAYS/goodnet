// What the downloads do with a finished file through the shell: to the Recycle Bin and back, and dragged out of a window
// (wv_recycle_file, wv_unrecycle_file, wv_drag_file in wvshim.h). A file is never deleted for good here.
#define WVSHIM_BUILD
#include "wvshim.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wrl.h>

#include <cwchar>
#include <memory>
#include <string>
#include <thread>

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

namespace {

// The most a window waits for the shell to move one file.
const DWORD BIN_WAIT_MS = 10000;
const wchar_t BIN_FOLDER[] = L"\\$Recycle.Bin\\";

const wchar_t* wc(const uint16_t* s) { return reinterpret_cast<const wchar_t*>(s); }

bool plain_file(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0;
}

// Refuses a delete that would not go to the Recycle Bin, and keeps where the file went.
class BinSink : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IFileOperationProgressSink> {
public:
    bool refused = false;
    bool moved = false;
    std::wstring to;

    IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
        if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK;
        refused = true;
        return E_ABORT;
    }
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem* made) override {
        LPWSTR name = nullptr;
        moved = SUCCEEDED(hr) && made;
        if (moved && SUCCEEDED(made->GetDisplayName(SIGDN_FILESYSPATH, &name)) && name) to = name;
        CoTaskMemFree(name);
        return S_OK;
    }
    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }
};

int32_t recycle(const std::wstring& file, std::wstring& to) {
    ComPtr<IFileOperation> op;
    ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op)))) return WV_BIN_FAILED;
    if (FAILED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item)))) return WV_BIN_FAILED;
    auto sink = Make<BinSink>();
    if (!sink) return WV_BIN_FAILED;
    // No window of the shell's: goodnet says in its own words how it ended.
    op->SetOperationFlags(FOF_NO_UI | FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
    if (FAILED(op->DeleteItem(item.Get(), sink.Get()))) return WV_BIN_FAILED;
    op->PerformOperations();
    if (sink->refused) return WV_BIN_NONE;
    if (plain_file(file)) return WV_BIN_FAILED;
    to = sink->to;
    return sink->moved ? WV_BIN_DONE : WV_BIN_FAILED;
}

// A drive that never has a Recycle Bin: a network one, by its letter or its own path.
bool no_bin(const std::wstring& file) {
    if (file.size() < 3 || file[1] != L':') return true;
    std::wstring root = file.substr(0, 2) + L"\\";
    return GetDriveTypeW(root.c_str()) == DRIVE_REMOTE;
}

struct BinJob {
    std::wstring file;
    std::wstring to;
    int32_t result = WV_BIN_FAILED;
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~BinJob() { if (done) CloseHandle(done); }
};

HRESULT data_of(const std::wstring& file, ComPtr<IDataObject>& data) {
    ComPtr<IShellItem> item;
    HRESULT hr = SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item));
    return FAILED(hr) ? hr : item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
}

}  // namespace

int32_t wv_recycle_file(const uint16_t* path, uint16_t* out, int32_t capacity) {
    if (!path || !out || capacity <= 0) return WV_BIN_FAILED;
    out[0] = 0;
    std::wstring file = wc(path);
    if (!plain_file(file)) return WV_BIN_GONE;
    if (no_bin(file)) return WV_BIN_NONE;
    auto job = std::make_shared<BinJob>();
    if (!job->done) return WV_BIN_FAILED;
    job->file = file;
    try {
        // On a thread of its own, as the shell runs a message loop meanwhile and the window's must not run in between.
        std::thread([job] {
            // No CoUninitialize, as in wv_open_file.
            (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            job->result = recycle(job->file, job->to);
            SetEvent(job->done);
        }).detach();
    } catch (...) {
        return WV_BIN_FAILED;
    }
    if (WaitForSingleObject(job->done, BIN_WAIT_MS) != WAIT_OBJECT_0) return WV_BIN_FAILED;
    if (job->result == WV_BIN_DONE && job->to.size() < static_cast<size_t>(capacity)) {
        memcpy(out, job->to.c_str(), (job->to.size() + 1) * sizeof(wchar_t));
    }
    return job->result;
}

int32_t wv_unrecycle_file(const uint16_t* bin_path, const uint16_t* path) {
    if (!bin_path || !path) return WV_BIN_FAILED;
    std::wstring from = wc(bin_path), to = wc(path);
    size_t cut = from.find_last_of(L'\\');
    // Only a file in the bin, by the name Windows gives one there.
    if (cut == std::wstring::npos || from.compare(cut + 1, 2, L"$R") != 0 || from.size() < 3 ||
        _wcsnicmp(from.c_str() + 2, BIN_FOLDER, wcslen(BIN_FOLDER)) != 0) return WV_BIN_FAILED;
    if (!plain_file(from)) return WV_BIN_GONE;
    if (!MoveFileExW(from.c_str(), to.c_str(), 0)) return WV_BIN_FAILED;
    // The note of where it came from, which Windows keeps beside it, would be an empty entry in the bin.
    std::wstring note = from;
    note[cut + 2] = L'I';
    DeleteFileW(note.c_str());
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, to.c_str(), nullptr);
    return WV_BIN_DONE;
}

int32_t wv_drag_file(void* hwnd, const uint16_t* path) {
    if (!path) return E_INVALIDARG;
    // Without the button held the drag would end where it began, or wait for a press.
    if (GetKeyState(VK_LBUTTON) >= 0) return S_FALSE;
    std::wstring file = wc(path);
    if (!plain_file(file)) return E_INVALIDARG;
    ComPtr<IDataObject> data;
    HRESULT hr = data_of(file, data);
    if (FAILED(hr)) return hr;
    DWORD effect = DROPEFFECT_NONE;
    // Never a move: the file stays where the list says it is.
    return SHDoDragDrop(static_cast<HWND>(hwnd), data.Get(), nullptr, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
}

#ifdef WVSHIM_TEST
int32_t wv_test_drag_data(const uint16_t* path, uint16_t* out, int32_t capacity) {
    if (!path || !out || capacity <= 0) return E_INVALIDARG;
    ComPtr<IDataObject> data;
    HRESULT hr = data_of(wc(path), data);
    if (FAILED(hr)) return hr;
    FORMATETC f{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    hr = data->GetData(&f, &m);
    if (FAILED(hr)) return hr;
    UINT n = DragQueryFileW(static_cast<HDROP>(m.hGlobal), 0, reinterpret_cast<wchar_t*>(out), static_cast<UINT>(capacity));
    UINT files = DragQueryFileW(static_cast<HDROP>(m.hGlobal), 0xFFFFFFFF, nullptr, 0);
    ReleaseStgMedium(&m);
    return files == 1 ? static_cast<int32_t>(n) : -1;
}
#endif
