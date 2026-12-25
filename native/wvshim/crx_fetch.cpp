// The download of a Chrome Web Store package. One request to the Store's update service, which
// answers with one 302 to the package's own host; that is followed once, and only to an https
// address on the allowed hosts. The body streams to a new file under the caller's path, capped at
// 100 MB and cut off at 60 s. Nothing is sent with a cookie. The download touches no WebView2
// object, so it may run on any thread.
#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"
#include "crx_fetch.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cwctype>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef WVSHIM_TEST
#include <atomic>
#endif

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

static_assert(static_cast<int32_t>(fetch::Outcome::Ok) == WV_FETCH_OK, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::Refused) == WV_FETCH_REFUSED, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::TooBig) == WV_FETCH_TOO_BIG, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::TimedOut) == WV_FETCH_TIMED_OUT, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::Certificate) == WV_FETCH_CERTIFICATE, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::Failed) == WV_FETCH_FAILED, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::Cancelled) == WV_FETCH_CANCELLED, "fetch outcomes");
static_assert(static_cast<int32_t>(fetch::Outcome::File) == WV_FETCH_FILE, "fetch outcomes");

namespace fetch {
namespace {

constexpr wchar_t kBlobHost[] = L"clients2.googleusercontent.com";
constexpr wchar_t kUpdatePath[] =
    L"https://clients2.google.com/service/update2/crx?response=redirect&prodversion=";
constexpr size_t kChunk = 65536;
constexpr DWORD kResolveMs = 15000;
constexpr DWORD kConnectMs = 15000;
constexpr DWORD kSendMs = 30000;
constexpr DWORD kReceiveMs = 60000;
constexpr size_t kMaxRuntime = 32;
constexpr size_t kCheckMax = 65536;
constexpr wchar_t kCheckPath[] = L"https://clients2.google.com/service/update2/crx?prodversion=";

// What one request gave: a network error, a certificate the engine refused, or an answer.
enum class Net { Ok, Timeout, Certificate, Failed };

Net NetOf(DWORD error) {
    if (error == ERROR_WINHTTP_TIMEOUT) return Net::Timeout;
    switch (error) {
        case ERROR_WINHTTP_SECURE_FAILURE:
        case ERROR_WINHTTP_SECURE_INVALID_CERT:
        case ERROR_WINHTTP_SECURE_CERT_REVOKED:
        case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
        case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
        case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE:
        case ERROR_WINHTTP_SECURE_INVALID_CA:
        case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
            return Net::Certificate;
        default:
            return Net::Failed;
    }
}

#ifdef WVSHIM_TEST
// One scripted answer: its status and Location, its body (the bytes, or length copies of fill),
// the time the answer takes on the test clock, and whether the certificate is refused.
struct Answer {
    uint32_t status = 0;
    std::wstring location;
    bool use_bytes = false;
    std::vector<uint8_t> bytes;
    size_t length = 0;
    uint8_t fill = 0;
    uint64_t delay_ms = 0;
    bool certificate = false;
    bool rate_limited = false;
};

std::mutex g_seam_mutex;  // guards g_answers and g_urls
std::deque<Answer> g_answers;
std::vector<std::wstring> g_urls;
std::atomic<uint64_t> g_clock_offset{0};
std::atomic<int64_t> g_cancel_after{-1};
std::atomic<uint64_t> g_handed{0};
#endif

// The caps of one download: its size and the time the whole of it may take.
struct Limits {
    uint64_t bytes;
    uint64_t deadline_ms;
};
constexpr Limits kPackage{kMaxBytes, kDeadlineMs};

uint64_t Now() {
    uint64_t now = GetTickCount64();
#ifdef WVSHIM_TEST
    now += g_clock_offset.load();
#endif
    return now;
}

bool Expired(uint64_t start, uint64_t deadline = kDeadlineMs) {
    return Now() - start > deadline;
}

class Session {
public:
    virtual ~Session() {}
    // Sends a GET for url and reads the status and the Location header.
    virtual Net Open(const std::wstring& url, uint32_t* status, std::wstring* location) = 0;
    // The bytes the body has ready, not taken; 0 at its end.
    virtual Net Available(uint64_t* count) = 0;
    virtual Net Read(uint8_t* buf, size_t size, size_t* got) = 0;
    // Whether the answer is a rate limit of the API: HTTP 403 with X-RateLimit-Remaining 0.
    virtual bool RateLimited() const { return false; }
    // The size the answer says its body has; 0 when it does not say.
    virtual uint64_t Length() { return 0; }
};

class WinHttpSession : public Session {
public:
    explicit WinHttpSession(const std::wstring& agent) {
        session_ = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session_) return;
        DWORD disable = WINHTTP_DISABLE_COOKIES;
        WinHttpSetOption(session_, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        WinHttpSetOption(session_, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        WinHttpSetTimeouts(session_, kResolveMs, kConnectMs, kSendMs, kReceiveMs);
    }

    ~WinHttpSession() override {
        if (request_) WinHttpCloseHandle(request_);
        if (connect_) WinHttpCloseHandle(connect_);
        if (session_) WinHttpCloseHandle(session_);
    }

    Net Open(const std::wstring& url, uint32_t* status, std::wstring* location) override {
        if (!session_) return Net::Failed;
        URL_COMPONENTS uc = {};
        uc.dwStructSize = sizeof(uc);
        std::vector<wchar_t> host(256), path(8192), extra(8192);
        uc.lpszHostName = host.data();
        uc.dwHostNameLength = static_cast<DWORD>(host.size());
        uc.lpszUrlPath = path.data();
        uc.dwUrlPathLength = static_cast<DWORD>(path.size());
        uc.lpszExtraInfo = extra.data();
        uc.dwExtraInfoLength = static_cast<DWORD>(extra.size());
        if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return Net::Failed;
        if (uc.nScheme != INTERNET_SCHEME_HTTPS) return Net::Failed;
        std::wstring target(uc.lpszUrlPath, uc.dwUrlPathLength);
        target.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
        std::wstring name(uc.lpszHostName, uc.dwHostNameLength);
        connect_ = WinHttpConnect(session_, name.c_str(), uc.nPort, 0);
        if (!connect_) return NetOf(GetLastError());
        request_ = WinHttpOpenRequest(connect_, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!request_) return NetOf(GetLastError());
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request_, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        if (!WinHttpSendRequest(request_, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            return NetOf(GetLastError());
        }
        if (!WinHttpReceiveResponse(request_, nullptr)) return NetOf(GetLastError());
        DWORD code = 0;
        DWORD size = sizeof(code);
        if (!WinHttpQueryHeaders(request_, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX)) {
            return NetOf(GetLastError());
        }
        *status = code;
        if (code == 403) {
            const std::wstring header = L"X-RateLimit-Remaining";
            DWORD header_bytes = 0;
            WinHttpQueryHeaders(request_, WINHTTP_QUERY_CUSTOM, header.c_str(), nullptr, &header_bytes,
                                WINHTTP_NO_HEADER_INDEX);
            if (header_bytes > 0) {
                std::vector<wchar_t> value(header_bytes / sizeof(wchar_t) + 1, 0);
                if (WinHttpQueryHeaders(request_, WINHTTP_QUERY_CUSTOM, header.c_str(), value.data(), &header_bytes,
                                        WINHTTP_NO_HEADER_INDEX)) {
                    rate_limited_ = std::wstring(value.data()) == L"0";
                }
            }
        }
        location->clear();
        DWORD bytes = 0;
        WinHttpQueryHeaders(request_, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes,
                            WINHTTP_NO_HEADER_INDEX);
        if (bytes > 0) {
            std::vector<wchar_t> text(bytes / sizeof(wchar_t) + 1, 0);
            if (WinHttpQueryHeaders(request_, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, text.data(),
                                    &bytes, WINHTTP_NO_HEADER_INDEX)) {
                *location = text.data();
            }
        }
        return Net::Ok;
    }

    bool RateLimited() const override { return rate_limited_; }

    uint64_t Length() override {
        DWORD length = 0;
        DWORD size = sizeof(length);
        return WinHttpQueryHeaders(request_, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                   &length, &size, WINHTTP_NO_HEADER_INDEX) ? length : 0;
    }

    Net Available(uint64_t* count) override {
        DWORD n = 0;
        if (!WinHttpQueryDataAvailable(request_, &n)) return NetOf(GetLastError());
        *count = n;
        return Net::Ok;
    }

    Net Read(uint8_t* buf, size_t size, size_t* got) override {
        DWORD n = 0;
        if (!WinHttpReadData(request_, buf, static_cast<DWORD>(size), &n)) return NetOf(GetLastError());
        *got = n;
        return Net::Ok;
    }

private:
    HINTERNET session_ = nullptr;
    HINTERNET connect_ = nullptr;
    HINTERNET request_ = nullptr;
    bool rate_limited_ = false;
};

#ifdef WVSHIM_TEST
// The scripted transport: the next queued answer, its body served from memory, and no socket.
class ScriptedSession : public Session {
public:
    bool RateLimited() const override { return current_.rate_limited; }

    uint64_t Length() override { return current_.length; }

    Net Open(const std::wstring& url, uint32_t* status, std::wstring* location) override {
        std::lock_guard<std::mutex> lock(g_seam_mutex);
        g_urls.push_back(url);
        if (g_answers.empty()) return Net::Failed;
        current_ = g_answers.front();
        g_answers.pop_front();
        g_clock_offset += current_.delay_ms;
        if (current_.certificate) return Net::Certificate;
        *status = current_.status;
        *location = current_.location;
        offset_ = 0;
        return Net::Ok;
    }

    // Like WinHTTP, reports the body a piece at a time.
    Net Available(uint64_t* count) override {
        *count = std::min<uint64_t>(current_.length - offset_, kChunk);
        return Net::Ok;
    }

    Net Read(uint8_t* buf, size_t size, size_t* got) override {
        size_t left = current_.length - offset_;
        size_t n = std::min(size, left);
        if (current_.use_bytes) {
            std::copy(current_.bytes.begin() + offset_, current_.bytes.begin() + offset_ + n, buf);
        } else {
            std::fill(buf, buf + n, current_.fill);
        }
        offset_ += n;
        g_handed += n;
        *got = n;
        return Net::Ok;
    }

private:
    Answer current_;
    size_t offset_ = 0;
};
#endif

std::unique_ptr<Session> NewSession(const std::wstring& agent) {
#ifdef WVSHIM_TEST
    (void)agent;
    return std::unique_ptr<Session>(new ScriptedSession());
#else
    return std::unique_ptr<Session>(new WinHttpSession(agent));
#endif
}

// The redirect rule: an https address with no user name, the default port, and exactly the Store's
// package host (clients2.googleusercontent.com). Anything else is refused.
bool AllowedRedirect(const std::wstring& url) {
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    std::vector<wchar_t> host(256), user(256), password(256);
    uc.lpszHostName = host.data();
    uc.dwHostNameLength = static_cast<DWORD>(host.size());
    uc.lpszUserName = user.data();
    uc.dwUserNameLength = static_cast<DWORD>(user.size());
    uc.lpszPassword = password.data();
    uc.dwPasswordLength = static_cast<DWORD>(password.size());
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;
    if (uc.nScheme != INTERNET_SCHEME_HTTPS || uc.nPort != INTERNET_DEFAULT_HTTPS_PORT) return false;
    if (uc.dwUserNameLength > 0 || uc.dwPasswordLength > 0) return false;
    std::wstring name(uc.lpszHostName, uc.dwHostNameLength);
    for (auto& c : name) c = static_cast<wchar_t>(std::towlower(c));
    return name == kBlobHost;
}

bool ValidId(const std::wstring& id) {
    if (id.size() != 32) return false;
    for (wchar_t c : id) {
        if (c < L'a' || c > L'p') return false;
    }
    return true;
}

bool ValidRuntime(const std::wstring& version) {
    if (version.empty() || version.size() > kMaxRuntime) return false;
    for (wchar_t c : version) {
        if (!((c >= L'0' && c <= L'9') || c == L'.')) return false;
    }
    return true;
}

// Streams the body into out, under the size cap, the deadline and the cancel flag. total gets the
// bytes written so far, and percent, when not null, how much of the body that is.
Outcome Stream(Session* body, HANDLE out, uint64_t start, volatile int32_t* cancel, uint64_t* total,
               const Limits& lim = kPackage, volatile int32_t* percent = nullptr) {
    const uint64_t whole = percent ? body->Length() : 0;
    std::vector<uint8_t> buf(kChunk);
    uint64_t written = 0;
    for (;;) {
        if (cancel && *cancel != 0) return Outcome::Cancelled;
        uint64_t avail = 0;
        switch (body->Available(&avail)) {
            case Net::Timeout: return Outcome::TimedOut;
            case Net::Certificate: return Outcome::Certificate;
            case Net::Failed: return Outcome::Failed;
            case Net::Ok: break;
        }
        if (Expired(start, lim.deadline_ms)) return Outcome::TimedOut;
        if (avail == 0) break;
        if (avail > lim.bytes - written) return Outcome::TooBig;
        size_t want = static_cast<size_t>(std::min<uint64_t>(avail, buf.size()));
        size_t got = 0;
        switch (body->Read(buf.data(), want, &got)) {
            case Net::Timeout: return Outcome::TimedOut;
            case Net::Certificate: return Outcome::Certificate;
            case Net::Failed: return Outcome::Failed;
            case Net::Ok: break;
        }
        if (got == 0) return Outcome::Failed;
        DWORD done = 0;
        if (!WriteFile(out, buf.data(), static_cast<DWORD>(got), &done, nullptr) || done != got) {
            return Outcome::File;
        }
        written += got;
        *total = written;
        if (whole > 0) *percent = static_cast<int32_t>(std::min(written, whole) * 100 / whole);
#ifdef WVSHIM_TEST
        if (g_cancel_after.load() >= 0 && g_handed.load() >= static_cast<uint64_t>(g_cancel_after.load()) && cancel) {
            *cancel = 1;
        }
#endif
    }
    *total = written;
    return Outcome::Ok;
}

// Streams an answer's body into a new file. A failed or cancelled download leaves no file.
Outcome Save(Session* body, const std::wstring& file, uint64_t start, volatile int32_t* cancel, uint64_t* bytes,
             const Limits& lim = kPackage, volatile int32_t* percent = nullptr) {
    HANDLE out = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return Outcome::File;
    uint64_t total = 0;
    Outcome result = Stream(body, out, start, cancel, &total, lim, percent);
    CloseHandle(out);
    if (result != Outcome::Ok) {
        DeleteFileW(file.c_str());
        total = 0;
    }
    *bytes = total;
    return result;
}

std::wstring AgentOf(const std::wstring& runtime) {
    return L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/" + runtime +
           L" Safari/537.36";
}

// The whole download: the update request, the one redirect, and the body into file.
Outcome Download(const std::wstring& id, const std::wstring& runtime, const std::wstring& file,
                 volatile int32_t* cancel, volatile int32_t* percent, uint32_t* status, uint64_t* bytes) {
    const uint64_t start = Now();
    std::wstring agent = AgentOf(runtime);
    std::wstring first = std::wstring(kUpdatePath) + runtime + L"&acceptformat=crx3&x=id%3D" + id + L"%26uc";
    std::unique_ptr<Session> hop = NewSession(agent);
    uint32_t code = 0;
    std::wstring location;
    switch (hop->Open(first, &code, &location)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start)) return Outcome::TimedOut;
    if (code != 302) return Outcome::Failed;
    if (!AllowedRedirect(location)) return Outcome::Refused;

    std::unique_ptr<Session> body = NewSession(agent);
    std::wstring again;
    switch (body->Open(location, &code, &again)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start)) return Outcome::TimedOut;
    if (code == 302) return Outcome::Refused;
    if (code != 200) return Outcome::Failed;
    *status = code;
    return Save(body.get(), file, start, cancel, bytes, kPackage, percent);
}

// The download of a package from the codebase address of an update answer: the same host rule as the
// redirect, one request, and no redirect followed.
Outcome Blob(const std::wstring& url, const std::wstring& runtime, const std::wstring& file, volatile int32_t* cancel,
             uint32_t* status, uint64_t* bytes) {
    if (!AllowedRedirect(url)) return Outcome::Refused;
    const uint64_t start = Now();
    std::unique_ptr<Session> body = NewSession(AgentOf(runtime));
    std::wstring again;
    switch (body->Open(url, status, &again)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start)) return Outcome::TimedOut;
    if (*status >= 300 && *status < 400) return Outcome::Refused;
    if (*status != 200) return Outcome::Failed;
    return Save(body.get(), file, start, cancel, bytes);
}

// Reads a whole answer into text, under kCheckMax and the deadline.
Outcome ReadText(Session* body, uint64_t start, std::string* text) {
    std::vector<uint8_t> buf(kChunk);
    for (;;) {
        uint64_t avail = 0;
        switch (body->Available(&avail)) {
            case Net::Timeout: return Outcome::TimedOut;
            case Net::Certificate: return Outcome::Certificate;
            case Net::Failed: return Outcome::Failed;
            case Net::Ok: break;
        }
        if (Expired(start)) return Outcome::TimedOut;
        if (avail == 0) return Outcome::Ok;
        if (avail > kCheckMax - text->size()) return Outcome::TooBig;
        size_t want = static_cast<size_t>(std::min<uint64_t>(avail, buf.size()));
        size_t got = 0;
        switch (body->Read(buf.data(), want, &got)) {
            case Net::Timeout: return Outcome::TimedOut;
            case Net::Certificate: return Outcome::Certificate;
            case Net::Failed: return Outcome::Failed;
            case Net::Ok: break;
        }
        if (got == 0) return Outcome::Failed;
        text->append(reinterpret_cast<const char*>(buf.data()), got);
    }
}

// The update check: one GET of the update service for the installed version. A redirect is refused.
Outcome Check(const std::wstring& id, const std::wstring& installed, const std::wstring& runtime, uint32_t* status,
              std::string* text) {
    const uint64_t start = Now();
    std::wstring url = std::wstring(kCheckPath) + runtime + L"&acceptformat=crx3&x=id%3D" + id + L"%26v%3D" + installed +
                       L"%26uc";
    std::unique_ptr<Session> session = NewSession(AgentOf(runtime));
    std::wstring location;
    switch (session->Open(url, status, &location)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start)) return Outcome::TimedOut;
    if (*status >= 300 && *status < 400) return Outcome::Refused;
    if (*status != 200) return Outcome::Failed;
    return ReadText(session.get(), start, text);
}

}  // namespace
}  // namespace fetch

namespace fetch {
namespace {

// The updater's requests: the release list of the repository and the release's assets. They carry the
// updater's own agent name and no cookie, and they touch no WebView2 object.
constexpr wchar_t kUpdateAgent[] = L"goodnet-updater";
constexpr wchar_t kApiHost[] = L"api.github.com";
constexpr wchar_t kReleaseHost[] = L"github.com";
constexpr wchar_t kAssetHostA[] = L"objects.githubusercontent.com";
constexpr wchar_t kAssetHostB[] = L"release-assets.githubusercontent.com";
// An installer is larger than a package, and its download may take ten minutes.
constexpr Limits kInstaller{536870912ULL, 600000};

// The host of an https address with no user name, no password and the default port, in lower case;
// empty for any other address.
std::wstring PlainHttpsHost(const std::wstring& url) {
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    std::vector<wchar_t> host(256), user(256), password(256);
    uc.lpszHostName = host.data();
    uc.dwHostNameLength = static_cast<DWORD>(host.size());
    uc.lpszUserName = user.data();
    uc.dwUserNameLength = static_cast<DWORD>(user.size());
    uc.lpszPassword = password.data();
    uc.dwPasswordLength = static_cast<DWORD>(password.size());
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return L"";
    if (uc.nScheme != INTERNET_SCHEME_HTTPS || uc.nPort != INTERNET_DEFAULT_HTTPS_PORT) return L"";
    if (uc.dwUserNameLength > 0 || uc.dwPasswordLength > 0) return L"";
    std::wstring name(uc.lpszHostName, uc.dwHostNameLength);
    for (auto& c : name) c = static_cast<wchar_t>(std::towlower(c));
    return name;
}

// The latest release as JSON: one GET of the API address, no redirect followed.
Outcome Latest(const std::wstring& url, uint32_t* status, std::string* text) {
    if (PlainHttpsHost(url) != kApiHost) return Outcome::Refused;
    const uint64_t start = Now();
    std::unique_ptr<Session> session = NewSession(kUpdateAgent);
    std::wstring location;
    switch (session->Open(url, status, &location)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start)) return Outcome::TimedOut;
    if (*status >= 300 && *status < 400) return Outcome::Refused;
    if (*status == 403 && session->RateLimited()) return Outcome::RateLimited;
    if (*status != 200) return Outcome::Failed;
    return ReadText(session.get(), start, text);
}

// A release asset: one request to the release page, which must answer with one redirect to GitHub's
// storage, then the body of that address into a new file. Any other redirect is refused.
Outcome Asset(const std::wstring& url, const std::wstring& file, volatile int32_t* cancel, uint32_t* status,
              uint64_t* bytes) {
    if (PlainHttpsHost(url) != kReleaseHost) return Outcome::Refused;
    const uint64_t start = Now();
    std::unique_ptr<Session> hop = NewSession(kUpdateAgent);
    std::wstring location;
    switch (hop->Open(url, status, &location)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start, kInstaller.deadline_ms)) return Outcome::TimedOut;
    if (*status < 300 || *status >= 400) return Outcome::Failed;
    const std::wstring host = PlainHttpsHost(location);
    if (host != kAssetHostA && host != kAssetHostB) return Outcome::Refused;
    std::unique_ptr<Session> body = NewSession(kUpdateAgent);
    std::wstring again;
    uint32_t code = 0;
    switch (body->Open(location, &code, &again)) {
        case Net::Timeout: return Outcome::TimedOut;
        case Net::Certificate: return Outcome::Certificate;
        case Net::Failed: return Outcome::Failed;
        case Net::Ok: break;
    }
    if (Expired(start, kInstaller.deadline_ms)) return Outcome::TimedOut;
    *status = code;
    if (code >= 300 && code < 400) return Outcome::Refused;
    if (code != 200) return Outcome::Failed;
    return Save(body.get(), file, start, cancel, bytes, kInstaller);
}

}  // namespace
}  // namespace fetch

#ifdef WVSHIM_TEST
// The seams of the scripted transport (wvshim.h). They hold g_seam_mutex or are atomic.
void wv_test_fetch_answer(int32_t status, const uint16_t* location, const uint8_t* body, size_t body_length,
                          uint8_t fill, int32_t delay_ms, int32_t certificate) {
    fetch::Answer answer;
    answer.status = static_cast<uint32_t>(status);
    if (location) answer.location = reinterpret_cast<const wchar_t*>(location);
    answer.length = body_length;
    if (body) {
        answer.use_bytes = true;
        answer.bytes.assign(body, body + body_length);
    }
    answer.fill = fill;
    answer.delay_ms = delay_ms > 0 ? static_cast<uint64_t>(delay_ms) : 0;
    answer.certificate = certificate != 0;
    std::lock_guard<std::mutex> lock(fetch::g_seam_mutex);
    fetch::g_answers.push_back(answer);
}

void wv_test_fetch_rate_limited(void) {
    fetch::Answer answer;
    answer.status = 403;
    answer.rate_limited = true;
    std::lock_guard<std::mutex> lock(fetch::g_seam_mutex);
    fetch::g_answers.push_back(answer);
}

void wv_test_fetch_reset(void) {
    std::lock_guard<std::mutex> lock(fetch::g_seam_mutex);
    fetch::g_answers.clear();
    fetch::g_urls.clear();
    fetch::g_clock_offset = 0;
    fetch::g_cancel_after = -1;
    fetch::g_handed = 0;
}

int32_t wv_test_fetch_url_count(void) {
    std::lock_guard<std::mutex> lock(fetch::g_seam_mutex);
    return static_cast<int32_t>(fetch::g_urls.size());
}

// The URL asked for at index, copied to out when it fits. Returns its length in units, or -1.
int32_t wv_test_fetch_url(int32_t index, uint16_t* out, int32_t capacity) {
    std::lock_guard<std::mutex> lock(fetch::g_seam_mutex);
    if (index < 0 || static_cast<size_t>(index) >= fetch::g_urls.size()) return -1;
    const std::wstring& url = fetch::g_urls[static_cast<size_t>(index)];
    if (out && capacity > static_cast<int32_t>(url.size())) {
        for (size_t i = 0; i < url.size(); ++i) out[i] = static_cast<uint16_t>(url[i]);
        out[url.size()] = 0;
    }
    return static_cast<int32_t>(url.size());
}

void wv_test_fetch_cancel_after(int64_t bytes) {
    fetch::g_cancel_after = bytes;
}

int64_t wv_test_fetch_handed(void) {
    return static_cast<int64_t>(fetch::g_handed.load());
}
#endif

int32_t wv_crx_fetch(const uint16_t* id, const uint16_t* runtime_version, const uint16_t* staging_file,
                     volatile int32_t* cancel, volatile int32_t* percent, int32_t* result, int32_t* status, uint64_t* bytes) {
    if (!id || !runtime_version || !staging_file || !result || !status || !bytes) return E_INVALIDARG;
    std::wstring id_text = reinterpret_cast<const wchar_t*>(id);
    std::wstring runtime_text = reinterpret_cast<const wchar_t*>(runtime_version);
    std::wstring file = reinterpret_cast<const wchar_t*>(staging_file);
    if (!fetch::ValidId(id_text) || !fetch::ValidRuntime(runtime_text) || file.empty()) return E_INVALIDARG;
    uint32_t code = 0;
    uint64_t total = 0;
    fetch::Outcome outcome = fetch::Download(id_text, runtime_text, file, cancel, percent, &code, &total);
    *result = static_cast<int32_t>(outcome);
    *status = static_cast<int32_t>(code);
    *bytes = total;
    return S_OK;
}

int32_t wv_crx_check(const uint16_t* id, const uint16_t* installed_version, const uint16_t* runtime_version,
                     uint8_t* out, size_t capacity, size_t* length, int32_t* result, int32_t* status) {
    if (!id || !installed_version || !runtime_version || !out || !length || !result || !status) return E_INVALIDARG;
    std::wstring id_text = reinterpret_cast<const wchar_t*>(id);
    std::wstring installed_text = reinterpret_cast<const wchar_t*>(installed_version);
    std::wstring runtime_text = reinterpret_cast<const wchar_t*>(runtime_version);
    if (!fetch::ValidId(id_text) || !fetch::ValidRuntime(installed_text) || !fetch::ValidRuntime(runtime_text)) {
        return E_INVALIDARG;
    }
    uint32_t code = 0;
    std::string text;
    fetch::Outcome outcome = fetch::Check(id_text, installed_text, runtime_text, &code, &text);
    *length = 0;
    if (outcome == fetch::Outcome::Ok) {
        if (text.size() > capacity) {
            outcome = fetch::Outcome::TooBig;
        } else {
            std::copy(text.begin(), text.end(), out);
            *length = text.size();
        }
    }
    *result = static_cast<int32_t>(outcome);
    *status = static_cast<int32_t>(code);
    return S_OK;
}

int32_t wv_crx_fetch_blob(const uint16_t* url, const uint16_t* runtime_version, const uint16_t* staging_file,
                          volatile int32_t* cancel, int32_t* result, int32_t* status, uint64_t* bytes) {
    if (!url || !runtime_version || !staging_file || !result || !status || !bytes) return E_INVALIDARG;
    std::wstring url_text = reinterpret_cast<const wchar_t*>(url);
    std::wstring runtime_text = reinterpret_cast<const wchar_t*>(runtime_version);
    std::wstring file = reinterpret_cast<const wchar_t*>(staging_file);
    if (!fetch::ValidRuntime(runtime_text) || file.empty()) return E_INVALIDARG;
    uint32_t code = 0;
    uint64_t total = 0;
    fetch::Outcome outcome = fetch::Blob(url_text, runtime_text, file, cancel, &code, &total);
    *result = static_cast<int32_t>(outcome);
    *status = static_cast<int32_t>(code);
    *bytes = total;
    return S_OK;
}

int32_t wv_update_get(const uint16_t* url, uint8_t* out, size_t capacity, size_t* length, int32_t* result,
                      int32_t* status) {
    if (!url || !out || !length || !result || !status) return E_INVALIDARG;
    std::wstring url_text = reinterpret_cast<const wchar_t*>(url);
    uint32_t code = 0;
    std::string text;
    fetch::Outcome outcome = fetch::Latest(url_text, &code, &text);
    *length = 0;
    if (outcome == fetch::Outcome::Ok) {
        if (text.size() > capacity) {
            outcome = fetch::Outcome::TooBig;
        } else {
            std::copy(text.begin(), text.end(), out);
            *length = text.size();
        }
    }
    *result = static_cast<int32_t>(outcome);
    *status = static_cast<int32_t>(code);
    return S_OK;
}

int32_t wv_update_download(const uint16_t* url, const uint16_t* staging_file, volatile int32_t* cancel,
                           int32_t* result, int32_t* status, uint64_t* bytes) {
    if (!url || !staging_file || !result || !status || !bytes) return E_INVALIDARG;
    std::wstring url_text = reinterpret_cast<const wchar_t*>(url);
    std::wstring file = reinterpret_cast<const wchar_t*>(staging_file);
    if (file.empty()) return E_INVALIDARG;
    uint32_t code = 0;
    uint64_t total = 0;
    fetch::Outcome outcome = fetch::Asset(url_text, file, cancel, &code, &total);
    *result = static_cast<int32_t>(outcome);
    *status = static_cast<int32_t>(code);
    *bytes = total;
    return S_OK;
}
