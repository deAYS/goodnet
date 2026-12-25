#define WVSHIM_BUILD
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <winhttp.h>

#include "agent_net.h"
#include "wvshim.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

bool ipv4_local(uint32_t a) {
    uint32_t b1 = a >> 24, b2 = (a >> 16) & 255;
    return b1 == 0 || b1 == 10 || b1 == 127 || (b1 == 172 && b2 >= 16 && b2 <= 31) ||
           (b1 == 192 && b2 == 168) || (b1 == 169 && b2 == 254) ||
           // Addresses a provider or a private network such as Tailscale gives machines (100.64.0.0/10),
           // and multicast, reserved and broadcast ones, which no web site has.
           (b1 == 100 && b2 >= 64 && b2 <= 127) || b1 >= 224;
}

bool ipv6_local(const uint16_t g[8]) {
    bool zeros4 = g[0] == 0 && g[1] == 0 && g[2] == 0 && g[3] == 0;
    if (zeros4 && g[4] == 0 && g[5] == 0 && g[6] == 0 && (g[7] == 0 || g[7] == 1)) return true;
    // Unique-local, link-local, the old site-local and multicast.
    if ((g[0] & 0xFE00) == 0xFC00 || g[0] >= 0xFE80) return true;
    uint32_t last = (static_cast<uint32_t>(g[6]) << 16) | g[7];
    // ::a.b.c.d, ::ffff:a.b.c.d and ::ffff:0:a.b.c.d.
    if (zeros4 && ((g[4] == 0 && (g[5] == 0xFFFF || g[5] == 0)) || (g[4] == 0xFFFF && g[5] == 0))) return ipv4_local(last);
    if (g[0] == 0x64 && g[1] == 0xFF9B) {
        // A network's own translation to IPv4 (64:ff9b:1::/48), and the well-known one.
        if (g[2] == 1) return true;
        if (g[2] == 0 && g[3] == 0 && g[4] == 0 && g[5] == 0) return ipv4_local(last);
    }
    // 6to4.
    if (g[0] == 0x2002) return ipv4_local((static_cast<uint32_t>(g[1]) << 16) | g[2]);
    return false;
}

struct AgentNet {
    std::wstring folder;
    SOCKET listener = INVALID_SOCKET;
    int port = 0;
    std::atomic<bool> stopped{false};
    std::atomic<bool> local_ok{false};
    std::atomic<int> connections{0};
    std::mutex lock;
    // When each "host:port" was last refused as local.
    std::map<std::wstring, ULONGLONG> refused;
    // The processes known as the engine's, held so that no other process gets their ids.
    std::map<DWORD, HANDLE> known;
    // Its browser processes, as the engine named them, held as well.
    std::map<DWORD, HANDLE> browsers;
    int holders = 0;

    ~AgentNet() {
        if (listener != INVALID_SOCKET) closesocket(listener);
        for (auto& k : known) CloseHandle(k.second);
        for (auto& b : browsers) CloseHandle(b.second);
    }
};

namespace {

using NetPtr = std::shared_ptr<AgentNet>;

const size_t HEAD_MOST = 256 * 1024;
const size_t BUFFER_MOST = 256 * 1024;
const int CONNECTIONS_MOST = 1024;
const DWORD CONNECT_MS = 30000;
// How long one address may take before the next one is tried beside it.
const DWORD NEXT_ADDRESS_MS = 300;
// How often a quiet connection looks whether it is still allowed.
const int LOOK_MS = 1000;
// How long the network's proxy script is kept before it is looked for again, and how long the first
// connections wait for it.
const ULONGLONG SCRIPT_KEPT_MS = 300000;
// How long a refusal is remembered.
const ULONGLONG REFUSED_KEPT_MS = 120000;
const DWORD SCRIPT_WAIT_MS = 3000;

std::mutex nets_lock;
std::map<std::wstring, NetPtr> nets;

#ifdef WVSHIM_TEST
// What names stand for in a test, in place of a lookup: addresses apart by spaces, one with "!" before
// it judged as a public one. And the user's proxy settings.
std::mutex test_lock;
std::map<std::wstring, std::wstring> test_names;
bool test_proxy_set = false;
std::wstring test_proxy, test_bypass;
#endif

class Socket {
public:
    explicit Socket(SOCKET s = INVALID_SOCKET) : s_(s) {}
    ~Socket() { reset(); }
    Socket(Socket&& o) noexcept : s_(o.s_) { o.s_ = INVALID_SOCKET; }
    Socket& operator=(Socket&& o) noexcept {
        if (this != &o) {
            reset();
            s_ = o.s_;
            o.s_ = INVALID_SOCKET;
        }
        return *this;
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    SOCKET get() const { return s_; }
    explicit operator bool() const { return s_ != INVALID_SOCKET; }
    SOCKET release() {
        SOCKET s = s_;
        s_ = INVALID_SOCKET;
        return s;
    }
    void reset() {
        if (s_ != INVALID_SOCKET) closesocket(s_);
        s_ = INVALID_SOCKET;
    }

private:
    SOCKET s_;
};

Socket new_socket(int family) {
    return Socket(WSASocketW(family, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT));
}

struct Address {
    sockaddr_storage at{};
    int length = 0;
    bool local = false;
};

struct Target {
    std::wstring host;
    int port = 0;
};

bool same(const Target& a, const Target& b) { return a.host == b.host && a.port == b.port; }

std::wstring widen(const std::string& s) {
    std::wstring w;
    for (char c : s) w.push_back(static_cast<unsigned char>(c));
    return w;
}

std::string narrow(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    return s;
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
    return s;
}

std::wstring without_brackets(const std::wstring& host) {
    return host.size() > 2 && host[0] == L'[' ? host.substr(1, host.size() - 2) : host;
}

// "host", "host:port" or "[v6]:port".
bool read_target(const std::wstring& text, int port, Target* out) {
    size_t from = 0;
    if (!text.empty() && text[0] == L'[') {
        from = text.find(L']');
        if (from == std::wstring::npos) return false;
    }
    size_t colon = text.find(L':', from);
    out->host = lower(text.substr(0, colon));
    out->port = port;
    if (colon != std::wstring::npos) {
        std::wstring digits = text.substr(colon + 1);
        if (digits.empty() || digits.size() > 5) return false;
        out->port = 0;
        for (wchar_t c : digits) {
            if (c < L'0' || c > L'9') return false;
            out->port = out->port * 10 + (c - L'0');
        }
    }
    return !out->host.empty() && out->port > 0 && out->port < 65536;
}

// ---- Judging an address ----

// Whether the address is one of this PC's own, or of a machine on the same stretch of network: a
// provider may give every device at home a public address.
bool beside_us(const Address& a) {
    PMIB_UNICASTIPADDRESS_TABLE table = nullptr;
    if (GetUnicastIpAddressTable(a.at.ss_family, &table) != NO_ERROR || !table) return false;
    bool v4 = a.at.ss_family == AF_INET;
    const uint8_t* to = v4 ? reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in*>(&a.at)->sin_addr)
                           : reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in6*>(&a.at)->sin6_addr);
    const size_t bits = v4 ? 32 : 128;
    // 198.18.0.0/15 is what a VPN or proxy program with an adapter of its own gives every site.
    bool stand_in = v4 && to[0] == 198 && (to[1] & 0xFE) == 18;
    bool found = false;
    for (ULONG i = 0; i < table->NumEntries && !found && !stand_in; i++) {
        const MIB_UNICASTIPADDRESS_ROW& row = table->Table[i];
        const uint8_t* mine = v4 ? reinterpret_cast<const uint8_t*>(&row.Address.Ipv4.sin_addr)
                                 : reinterpret_cast<const uint8_t*>(&row.Address.Ipv6.sin6_addr);
        size_t prefix = row.OnLinkPrefixLength;
        // A prefix shorter than any a network has says nothing.
        if (prefix < (v4 ? 8u : 32u) || prefix > bits) prefix = bits;
        size_t whole = prefix / 8, rest = prefix % 8;
        found = memcmp(to, mine, whole) == 0 && (rest == 0 || ((to[whole] ^ mine[whole]) >> (8 - rest)) == 0);
    }
    FreeMibTable(table);
    return found;
}

bool address_local(const Address& a) {
    if (a.at.ss_family == AF_INET) {
        if (ipv4_local(ntohl(reinterpret_cast<const sockaddr_in*>(&a.at)->sin_addr.s_addr))) return true;
    } else {
        const auto* b = reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in6*>(&a.at)->sin6_addr);
        uint16_t g[8];
        for (int i = 0; i < 8; i++) g[i] = static_cast<uint16_t>((b[2 * i] << 8) | b[2 * i + 1]);
        if (ipv6_local(g)) return true;
    }
    return beside_us(a);
}

void look_up_text(const std::wstring& host, int flags, std::vector<Address>* out) {
    ADDRINFOW hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = flags;
    if (GetAddrInfoW(without_brackets(host).c_str(), nullptr, &hints, &list) != 0) return;
    for (ADDRINFOW* a = list; a; a = a->ai_next) {
        if ((a->ai_family != AF_INET && a->ai_family != AF_INET6) || a->ai_addrlen > sizeof(sockaddr_storage)) continue;
        Address one;
        memcpy(&one.at, a->ai_addr, a->ai_addrlen);
        one.length = static_cast<int>(a->ai_addrlen);
        one.local = address_local(one);
        out->push_back(one);
    }
    FreeAddrInfoW(list);
}

std::vector<Address> look_up(const Target& t) {
    std::vector<Address> found;
    bool said = false;
#ifdef WVSHIM_TEST
    std::wstring words;
    {
        std::lock_guard<std::mutex> g(test_lock);
        auto it = test_names.find(t.host);
        if (it != test_names.end()) words = it->second;
    }
    said = !words.empty();
    for (size_t from = 0; from < words.size();) {
        size_t end = (std::min)(words.find(L' ', from), words.size());
        std::wstring word = words.substr(from, end - from);
        bool judged_public = !word.empty() && word[0] == L'!';
        size_t before = found.size();
        look_up_text(judged_public ? word.substr(1) : word, AI_NUMERICHOST, &found);
        for (size_t i = before; judged_public && i < found.size(); i++) found[i].local = false;
        from = end + 1;
    }
#endif
    if (!said) look_up_text(t.host, 0, &found);
    for (auto& a : found) {
        u_short port = htons(static_cast<u_short>(t.port));
        if (a.at.ss_family == AF_INET) reinterpret_cast<sockaddr_in*>(&a.at)->sin_port = port;
        else reinterpret_cast<sockaddr_in6*>(&a.at)->sin6_port = port;
    }
    return found;
}

// ---- The user's own proxy ----

enum class Way { Direct, Http, Socks4, Socks5 };

struct Hop {
    Way way = Way::Direct;
    Target at;
};

std::vector<std::wstring> words_of(const std::wstring& text) {
    std::vector<std::wstring> out;
    size_t from = 0;
    while (from < text.size()) {
        size_t end = (std::min)(text.find_first_of(L"; \t\r\n", from), text.size());
        if (end > from) out.push_back(text.substr(from, end - from));
        from = end + 1;
    }
    return out;
}

// The part of a list of proxies that is for this kind of address: "host:port", or
// "http=host:port;https=host:port;socks=host:port".
std::vector<Hop> read_proxies(const std::wstring& text, bool secure) {
    std::vector<Hop> mine, socks;
    for (auto& word : words_of(text)) {
        Hop h;
        h.way = Way::Http;
        std::wstring at = lower(word);
        size_t equal = at.find(L'=');
        bool for_socks = false;
        if (equal != std::wstring::npos) {
            std::wstring kind = at.substr(0, equal);
            at = at.substr(equal + 1);
            for_socks = kind == L"socks";
            if (!for_socks && kind != (secure ? L"https" : L"http")) continue;
            if (for_socks) h.way = Way::Socks4;
        }
        size_t scheme = at.find(L"://");
        if (scheme != std::wstring::npos) {
            std::wstring s = at.substr(0, scheme);
            if (s == L"socks5" || s == L"socks") h.way = Way::Socks5;
            else if (s == L"socks4") h.way = Way::Socks4;
            at = at.substr(scheme + 3);
        }
        at = at.substr(0, at.find(L'/'));
        if (!read_target(at, h.way == Way::Http ? 80 : 1080, &h.at)) continue;
        (for_socks ? socks : mine).push_back(h);
    }
    return mine.empty() ? socks : mine;
}

bool bypassed(const std::wstring& list, const Target& t) {
    std::wstring bare = without_brackets(t.host);
    std::wstring full = t.host + L":" + std::to_wstring(t.port);
    for (auto& w : words_of(lower(list))) {
        if (w == L"<local>") {
            if (bare.find_first_of(L".:") == std::wstring::npos) return true;
            continue;
        }
        size_t scheme = w.find(L"://");
        std::wstring rule = scheme == std::wstring::npos ? w : w.substr(scheme + 3);
        if (rule.empty()) continue;
        if (PathMatchSpecW(t.host.c_str(), rule.c_str()) || PathMatchSpecW(bare.c_str(), rule.c_str()) || PathMatchSpecW(full.c_str(), rule.c_str())) return true;
    }
    return false;
}

std::wstring take(LPWSTR s) {
    std::wstring out = s ? s : L"";
    if (s) GlobalFree(s);
    return out;
}

// The address of the proxy script the network offers ("detect settings automatically"). Looking for
// it takes seconds where there is none, so that is done apart and the answer is kept.
struct OfferedScript {
    std::mutex lock;
    std::condition_variable came;
    std::wstring address;
    ULONGLONG at = 0;
    bool looking = false;
};

std::shared_ptr<OfferedScript> offered = std::make_shared<OfferedScript>();

std::wstring offered_script() {
    auto o = offered;
    std::unique_lock<std::mutex> g(o->lock);
    if (!o->looking && (!o->at || GetTickCount64() - o->at > SCRIPT_KEPT_MS)) {
        o->looking = true;
        try {
            std::thread([o] {
                LPWSTR found = nullptr;
                std::wstring address;
                if (WinHttpDetectAutoProxyConfigUrl(WINHTTP_AUTO_DETECT_TYPE_DHCP | WINHTTP_AUTO_DETECT_TYPE_DNS_A, &found)) address = take(found);
                std::lock_guard<std::mutex> h(o->lock);
                o->address = address;
                o->at = GetTickCount64();
                o->looking = false;
                o->came.notify_all();
            }).detach();
        } catch (...) {
            o->looking = false;
        }
    }
    if (!o->at) o->came.wait_for(g, std::chrono::milliseconds(SCRIPT_WAIT_MS), [&] { return o->at != 0; });
    return o->address;
}

std::vector<Hop> script_says(const std::wstring& script, const std::wstring& url, bool secure, bool* known) {
    std::vector<Hop> hops;
    HINTERNET session = WinHttpOpen(L"goodnet", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!session) return hops;
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
    WINHTTP_AUTOPROXY_OPTIONS o{};
    o.dwFlags = WINHTTP_AUTOPROXY_CONFIG_URL;
    o.lpszAutoConfigUrl = script.c_str();
    o.fAutoLogonIfChallenged = TRUE;
    WINHTTP_PROXY_INFO info{};
    if (WinHttpGetProxyForUrl(session, url.c_str(), &o, &info)) {
        *known = true;
        std::wstring list = take(info.lpszProxy);
        take(info.lpszProxyBypass);
        if (info.dwAccessType == WINHTTP_ACCESS_TYPE_NAMED_PROXY) hops = read_proxies(list, secure);
    }
    WinHttpCloseHandle(session);
    return hops;
}

// How the user's own settings send a request to the target, best first, read anew each time: they
// can change while the agent runs. This PC is always reached directly, as a browser does.
std::vector<Hop> user_ways(const Target& t, bool secure) {
    std::vector<Hop> direct(1);
    bool loopback = t.host == L"localhost" || t.host == L"[::1]" ||
                    (t.host.compare(0, 4, L"127.") == 0 && t.host.find_first_not_of(L"0123456789.") == std::wstring::npos) ||
                    (t.host.size() > 10 && t.host.compare(t.host.size() - 10, 10, L".localhost") == 0);
    if (loopback) return direct;
    std::wstring script, list, bypass;
    bool detect = false, given = false;
#ifdef WVSHIM_TEST
    {
        std::lock_guard<std::mutex> g(test_lock);
        given = test_proxy_set;
        list = test_proxy;
        bypass = test_bypass;
    }
#endif
    if (!given) {
        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG config{};
        if (!WinHttpGetIEProxyConfigForCurrentUser(&config)) return direct;
        script = take(config.lpszAutoConfigUrl);
        list = take(config.lpszProxy);
        bypass = take(config.lpszProxyBypass);
        detect = config.fAutoDetect != FALSE;
    }
    if (detect) {
        std::wstring address = offered_script();
        if (!address.empty()) script = address;
    }
    if (!script.empty()) {
        bool known = false;
        std::wstring url = (secure ? L"https://" : L"http://") + t.host + L":" + std::to_wstring(t.port) + L"/";
        std::vector<Hop> hops = script_says(script, url, secure, &known);
        if (known) return hops.empty() ? direct : hops;
    }
    if (list.empty() || bypassed(bypass, t)) return direct;
    std::vector<Hop> hops = read_proxies(list, secure);
    return hops.empty() ? direct : hops;
}

// ---- Connecting ----

void set_blocking(SOCKET s, bool on) {
    u_long flag = on ? 0 : 1;
    ioctlsocket(s, FIONBIO, &flag);
}

// Connects to the first address that answers, trying the next one beside a slow one.
Socket connect_any(const std::vector<Address>& all, bool* local) {
    // IPv4 and IPv6 in turn, as one of them may lead nowhere.
    std::vector<Address> list, other;
    for (auto& a : all) (a.at.ss_family == all[0].at.ss_family ? list : other).push_back(a);
    for (size_t i = 0; i < other.size(); i++) list.insert(list.begin() + (std::min)(2 * i + 1, list.size()), other[i]);
    if (list.size() > 16) list.resize(16);
    struct Try {
        Socket s;
        bool local;
    };
    std::vector<Try> tries;
    size_t next = 0;
    ULONGLONG start = GetTickCount64(), last = 0;
    while (GetTickCount64() - start < CONNECT_MS && (next < list.size() || !tries.empty())) {
        if (next < list.size() && (tries.empty() || GetTickCount64() - last >= NEXT_ADDRESS_MS)) {
            const Address& a = list[next++];
            Socket s = new_socket(a.at.ss_family);
            if (!s) continue;
            set_blocking(s.get(), false);
            if (connect(s.get(), reinterpret_cast<const sockaddr*>(&a.at), a.length) != 0 && WSAGetLastError() != WSAEWOULDBLOCK) continue;
            tries.push_back({std::move(s), a.local});
            last = GetTickCount64();
        }
        fd_set done, bad;
        FD_ZERO(&done);
        FD_ZERO(&bad);
        for (auto& t : tries) {
            FD_SET(t.s.get(), &done);
            FD_SET(t.s.get(), &bad);
        }
        timeval wait{0, (next < list.size() ? 50 : 250) * 1000};
        if (select(0, nullptr, &done, &bad, &wait) == SOCKET_ERROR) break;
        for (size_t i = 0; i < tries.size();) {
            if (FD_ISSET(tries[i].s.get(), &done)) {
                *local = tries[i].local;
                return std::move(tries[i].s);
            }
            if (FD_ISSET(tries[i].s.get(), &bad)) tries.erase(tries.begin() + i);
            else i++;
        }
    }
    return Socket();
}

bool send_text(SOCKET s, const std::string& text) {
    size_t at = 0;
    while (at < text.size()) {
        int sent = send(s, text.data() + at, static_cast<int>((std::min)(text.size() - at, static_cast<size_t>(65536))), 0);
        if (sent <= 0) return false;
        at += sent;
    }
    return true;
}

bool read_exact(SOCKET s, unsigned char* to, int n) {
    while (n > 0) {
        int got = recv(s, reinterpret_cast<char*>(to), n, 0);
        if (got <= 0) return false;
        to += got;
        n -= got;
    }
    return true;
}

void answer_within(SOCKET s, DWORD ms) { setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms); }

// Asks a SOCKS proxy for the target: version 4 by an address, 5 by the name.
bool ask_socks(SOCKET s, Way way, const Target& t, const std::vector<Address>& found) {
    const std::string port{static_cast<char>(t.port >> 8), static_cast<char>(t.port & 255)};
    if (way == Way::Socks4) {
        for (auto& a : found) {
            if (a.at.ss_family != AF_INET) continue;
            std::string ip(reinterpret_cast<const char*>(&reinterpret_cast<const sockaddr_in*>(&a.at)->sin_addr), 4);
            unsigned char answer[8];
            return send_text(s, std::string("\x04\x01", 2) + port + ip + std::string(1, '\0')) && read_exact(s, answer, 8) && answer[1] == 0x5A;
        }
        return false;
    }
    std::string name = narrow(without_brackets(t.host));
    unsigned char hello[2], head[4], length = 0, rest[260];
    if (name.size() > 255 || !send_text(s, std::string("\x05\x01\x00", 3)) || !read_exact(s, hello, 2) || hello[1] != 0) return false;
    std::string ask = std::string("\x05\x01\x00\x03", 4) + static_cast<char>(name.size()) + name + port;
    if (!send_text(s, ask) || !read_exact(s, head, 4) || head[1] != 0) return false;
    int more = head[3] == 1 ? 4 : 16;
    if (head[3] == 3) {
        if (!read_exact(s, &length, 1)) return false;
        more = length;
    }
    return read_exact(s, rest, more + 2);
}

// ---- What the browser asks ----

struct Head {
    bool tunnel = false;
    Target to;
    // The request as a server reads it, the path alone in its first line.
    std::string direct;
    // The length of its body; -1 for one whose end is not told here.
    long long body = 0;
};

// Reads one request's head, up to and with its empty line. False when it is none a browser sends to
// a proxy.
bool read_head(const std::string& text, Head* out) {
    size_t line_end = text.find("\r\n");
    std::string line = text.substr(0, line_end);
    size_t a = line.find(' '), b = line.rfind(' ');
    if (a == std::string::npos || b <= a || line.compare(b + 1, 7, "HTTP/1.") != 0) return false;
    std::string method = line.substr(0, a), target = line.substr(a + 1, b - a - 1);
    out->tunnel = method == "CONNECT";
    if (out->tunnel) return read_target(widen(target), 0, &out->to);
    if (_strnicmp(target.c_str(), "http://", 7) != 0) return false;
    size_t end = target.find_first_of("/?#", 7);
    std::string at = target.substr(7, end == std::string::npos ? std::string::npos : end - 7);
    size_t user = at.rfind('@');
    if (user != std::string::npos) at = at.substr(user + 1);
    if (!read_target(widen(at), 80, &out->to)) return false;
    std::string path = end == std::string::npos ? "/" : target.substr(end);
    if (path[0] != '/') path = "/" + path;
    out->direct = method + " " + path + line.substr(b) + "\r\n";
    size_t from = line_end + 2;
    while (from < text.size()) {
        size_t next = text.find("\r\n", from);
        if (next == std::string::npos || next == from) break;
        std::string field = text.substr(from, next - from);
        from = next + 2;
        size_t colon = field.find(':');
        std::string name = field.substr(0, colon), value = colon == std::string::npos ? "" : field.substr(colon + 1);
        if (_stricmp(name.c_str(), "Content-Length") == 0) out->body = _strtoi64(value.c_str(), nullptr, 10);
        if (_stricmp(name.c_str(), "Transfer-Encoding") == 0) out->body = -1;
        if (_stricmp(name.c_str(), "Proxy-Authorization") == 0) continue;
        if (_stricmp(name.c_str(), "Proxy-Connection") == 0) field = "Connection:" + value;
        out->direct += field + "\r\n";
    }
    out->direct += "\r\n";
    return true;
}

// What the browser sends on over one connection.
struct Sender {
    // Everything passes as it is.
    bool raw = true;
    // Else every request must be for this target, and is rewritten as a server reads it.
    Target to;
    bool rewrite = false;
    long long body = 0;

    // Moves what can go from in to out. False when the connection must end.
    bool pass(std::string& in, std::string& out) {
        while (!in.empty()) {
            if (raw || body < 0) {
                out += in;
                in.clear();
            } else if (body > 0) {
                size_t n = static_cast<size_t>((std::min)(body, static_cast<long long>(in.size())));
                out.append(in, 0, n);
                in.erase(0, n);
                body -= n;
            } else {
                size_t end = in.find("\r\n\r\n");
                if (end == std::string::npos) return in.size() < HEAD_MOST;
                Head h;
                std::string head = in.substr(0, end + 4);
                // The connection was judged for one target: a request for another one does not go on it.
                if (!read_head(head, &h) || h.tunnel || !same(h.to, to)) return false;
                out += rewrite ? h.direct : head;
                in.erase(0, end + 4);
                body = h.body;
            }
        }
        return true;
    }
};

// Passes data both ways until one end is gone, or the connection is allowed no more.
void relay(const NetPtr& net, SOCKET browser, SOCKET server, bool local, std::string in, Sender sender) {
    set_blocking(browser, false);
    set_blocking(server, false);
    std::string to_server, to_browser;
    bool server_done = false;
    std::vector<char> buffer(65536);
    if (!sender.pass(in, to_server)) return;
    for (;;) {
        if (server_done && to_browser.empty()) {
            // The browser reads the end after all that came before it.
            shutdown(browser, SD_SEND);
            answer_within(browser, 2000);
            set_blocking(browser, true);
            while (recv(browser, buffer.data(), static_cast<int>(buffer.size()), 0) > 0) {
            }
            return;
        }
        WSAPOLLFD fds[2] = {{browser, 0, 0}, {server, 0, 0}};
        if (to_server.size() < BUFFER_MOST) fds[0].events |= POLLRDNORM;
        if (!to_browser.empty()) fds[0].events |= POLLWRNORM;
        if (!server_done && to_browser.size() < BUFFER_MOST) fds[1].events |= POLLRDNORM;
        if (!to_server.empty() && !server_done) fds[1].events |= POLLWRNORM;
        // One nothing is asked of is left out, as its end would be told again and again. Never both are.
        bool both = fds[0].events && fds[1].events;
        int ready = WSAPoll(fds[0].events ? fds : fds + 1, both ? 2 : 1, LOOK_MS);
        if (ready == SOCKET_ERROR || net->stopped || (local && !net->local_ok)) return;
        if (ready == 0) continue;
        if (fds[0].revents & (POLLERR | POLLNVAL)) return;
        if (fds[1].revents & (POLLERR | POLLNVAL)) server_done = true;
        if (fds[1].revents & (POLLRDNORM | POLLHUP) && !server_done && (fds[1].events & POLLRDNORM)) {
            int got = recv(server, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (got > 0) to_browser.append(buffer.data(), got);
            else if (got == 0 || WSAGetLastError() != WSAEWOULDBLOCK) server_done = true;
        }
        if (fds[0].revents & (POLLRDNORM | POLLHUP) && (fds[0].events & POLLRDNORM)) {
            int got = recv(browser, buffer.data(), static_cast<int>(buffer.size()), 0);
            // A browser never ends only its half.
            if (got == 0 || (got < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) return;
            if (got > 0) in.append(buffer.data(), got);
            if (!sender.pass(in, to_server)) return;
        }
        if (!to_browser.empty() && (fds[0].revents & POLLWRNORM)) {
            int sent = send(browser, to_browser.data(), static_cast<int>(to_browser.size()), 0);
            if (sent < 0 && WSAGetLastError() != WSAEWOULDBLOCK) return;
            if (sent > 0) to_browser.erase(0, sent);
        }
        if (!to_server.empty() && !server_done && (fds[1].revents & POLLWRNORM)) {
            int sent = send(server, to_server.data(), static_cast<int>(to_server.size()), 0);
            if (sent < 0 && WSAGetLastError() != WSAEWOULDBLOCK) server_done = true;
            if (sent > 0) to_server.erase(0, sent);
        }
    }
}

// ---- Who asks ----

// Whether the process belongs to a page engine of goodnet's: a browser process the engine named, or one
// started by it or by goodnet itself, straight or through another one. Called with the lock held.
bool engine_of_ours(const NetPtr& net, DWORD pid) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    std::map<DWORD, std::pair<DWORD, std::wstring>> all;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(snapshot, &e); more; more = Process32NextW(snapshot, &e)) all[e.th32ProcessID] = {e.th32ParentProcessID, e.szExeFile};
    CloseHandle(snapshot);
    for (int step = 0; step < 8; step++) {
        if (pid == GetCurrentProcessId()) return step > 0;
        auto named = net->browsers.find(pid);
        if (named != net->browsers.end() && WaitForSingleObject(named->second, 0) == WAIT_TIMEOUT) return true;
        auto it = all.find(pid);
        if (it == all.end() || _wcsicmp(it->second.second.c_str(), L"msedgewebview2.exe") != 0) return false;
        pid = it->second.first;
    }
    return false;
}

// Whether the other end of a connection is the engine: another program, or another user of this PC,
// has no business here.
bool from_engine(const NetPtr& net, const sockaddr_in& peer) {
    ULONG size = 0;
    std::vector<char> bytes;
    DWORD r = ERROR_INSUFFICIENT_BUFFER;
    for (int i = 0; i < 5 && r == ERROR_INSUFFICIENT_BUFFER; i++) {
        bytes.resize(size + 4096);
        size = static_cast<ULONG>(bytes.size());
        r = GetExtendedTcpTable(bytes.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
    }
    if (r != NO_ERROR) return false;
    const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(bytes.data());
    DWORD pid = 0;
    for (DWORD i = 0; i < table->dwNumEntries && !pid; i++) {
        const MIB_TCPROW_OWNER_PID& row = table->table[i];
        if (static_cast<u_short>(row.dwLocalPort) == peer.sin_port && row.dwLocalAddr == peer.sin_addr.s_addr &&
            ntohs(static_cast<u_short>(row.dwRemotePort)) == net->port) pid = row.dwOwningPid;
    }
    if (!pid) return false;
    std::lock_guard<std::mutex> g(net->lock);
    auto it = net->known.find(pid);
    if (it != net->known.end()) {
        if (WaitForSingleObject(it->second, 0) == WAIT_TIMEOUT) return true;
        CloseHandle(it->second);
        net->known.erase(it);
    }
    HANDLE held = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!held) return false;
    if (!engine_of_ours(net, pid)) {
        CloseHandle(held);
        return false;
    }
    net->known[pid] = held;
    return true;
}

// ---- One connection ----

void note_refused(const NetPtr& net, const Target& t) {
    ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> g(net->lock);
    for (auto it = net->refused.begin(); it != net->refused.end();) it = now - it->second > REFUSED_KEPT_MS ? net->refused.erase(it) : std::next(it);
    net->refused[t.host + L":" + std::to_wstring(t.port)] = now;
}

void serve(const NetPtr& net, Socket browser, const sockaddr_in& peer) {
    if (!from_engine(net, peer)) return;
    std::string text;
    std::vector<char> buffer(16384);
    size_t end;
    while ((end = text.find("\r\n\r\n")) == std::string::npos) {
        if (text.size() > HEAD_MOST) return;
        int got = recv(browser.get(), buffer.data(), static_cast<int>(buffer.size()), 0);
        if (got <= 0 || net->stopped) return;
        text.append(buffer.data(), got);
    }
    Head head;
    if (!read_head(text.substr(0, end + 4), &head)) {
        send_text(browser.get(), "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        return;
    }
    const Target& t = head.to;
    // A request that leads nowhere is told by the connection's end, a tunnel by an answer, so either
    // is a failed load and no page.
    auto no = [&](const char* why) {
        if (head.tunnel) send_text(browser.get(), std::string("HTTP/1.1 ") + why + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    };
    const HostKind kind = host_kind(t.host);
    const bool allowed = net->local_ok;
    if (kind == HostKind::Invalid || (kind == HostKind::Local && !allowed)) {
        note_refused(net, t);
        no("403 Forbidden");
        return;
    }
    std::vector<Address> found = look_up(t);
    auto is_local = [](const Address& a) { return a.local; };
    const bool any_local = std::any_of(found.begin(), found.end(), is_local);
    if (!allowed) found.erase(std::remove_if(found.begin(), found.end(), is_local), found.end());
    for (const Hop& hop : user_ways(t, head.tunnel)) {
        // A proxy of the user's looks the name up itself, so there a name with any local address is refused.
        if (!allowed && any_local && (found.empty() || hop.way != Way::Direct)) {
            note_refused(net, t);
            no("403 Forbidden");
            return;
        }
        std::vector<Address> to = hop.way == Way::Direct ? found : look_up(hop.at);
        if (to.empty()) continue;
        bool local = false;
        Socket server = connect_any(to, &local);
        if (!server) continue;
        if (hop.way != Way::Direct) local = any_local || kind == HostKind::Local;
        BOOL on = TRUE;
        setsockopt(server.get(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
        setsockopt(server.get(), SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&on), sizeof on);
        set_blocking(server.get(), true);
        if (hop.way == Way::Socks4 || hop.way == Way::Socks5) {
            answer_within(server.get(), CONNECT_MS);
            if (!ask_socks(server.get(), hop.way, t, found)) continue;
        }
        Sender sender;
        sender.to = t;
        sender.raw = head.tunnel;
        sender.rewrite = hop.way != Way::Http;
        if (head.tunnel && hop.way != Way::Http) {
            text.erase(0, end + 4);
            if (!send_text(browser.get(), "HTTP/1.1 200 Connection established\r\n\r\n")) return;
        }
        relay(net, browser.get(), server.get(), local, std::move(text), sender);
        return;
    }
    no("502 Bad Gateway");
}

void accept_all(NetPtr net) {
    while (!net->stopped) {
        sockaddr_in peer{};
        int length = sizeof peer;
        auto s = std::make_shared<Socket>(accept(net->listener, reinterpret_cast<sockaddr*>(&peer), &length));
        if (!*s) {
            Sleep(20);
            continue;
        }
        if (net->stopped || net->connections >= CONNECTIONS_MOST) continue;
        SetHandleInformation(reinterpret_cast<HANDLE>(s->get()), HANDLE_FLAG_INHERIT, 0);
        BOOL on = TRUE;
        setsockopt(s->get(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
        net->connections++;
        try {
            std::thread([net, s, peer] {
                try {
                    serve(net, std::move(*s), peer);
                } catch (...) {
                }
                net->connections--;
            }).detach();
        } catch (...) {
            net->connections--;
        }
    }
}

sockaddr_in loopback(int port) {
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = htons(static_cast<u_short>(port));
    return at;
}

NetPtr start(const std::wstring& folder) {
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return nullptr;
    NetPtr net = std::make_shared<AgentNet>();
    net->folder = folder;
    Socket s = new_socket(AF_INET);
    if (!s) return nullptr;
    BOOL on = TRUE;
    setsockopt(s.get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
    sockaddr_in at = loopback(0);
    int length = sizeof at;
    if (bind(s.get(), reinterpret_cast<sockaddr*>(&at), sizeof at) != 0 || listen(s.get(), SOMAXCONN) != 0 ||
        getsockname(s.get(), reinterpret_cast<sockaddr*>(&at), &length) != 0) return nullptr;
    net->port = ntohs(at.sin_port);
    net->listener = s.release();
    try {
        std::thread([net] { accept_all(net); }).detach();
    } catch (...) {
        return nullptr;
    }
    return net;
}

}  // namespace

std::shared_ptr<AgentNet> agent_net_join(const std::wstring& folder) {
    std::lock_guard<std::mutex> g(nets_lock);
    auto it = nets.find(folder);
    NetPtr net = it != nets.end() ? it->second : start(folder);
    if (!net) return nullptr;
    nets[folder] = net;
    net->holders++;
    return net;
}

bool agent_net_leave(const std::shared_ptr<AgentNet>& net) {
    std::lock_guard<std::mutex> g(nets_lock);
    return --net->holders == 0;
}

void agent_net_end(const std::shared_ptr<AgentNet>& net) {
    std::lock_guard<std::mutex> g(nets_lock);
    if (net->holders > 0 || net->stopped) return;
    nets.erase(net->folder);
    net->stopped = true;
    // A connection of its own wakes the thread that waits for one.
    Socket s = new_socket(AF_INET);
    sockaddr_in at = loopback(net->port);
    if (s) connect(s.get(), reinterpret_cast<sockaddr*>(&at), sizeof at);
}

int agent_net_port(const std::shared_ptr<AgentNet>& net) { return net->port; }

void agent_net_engine(const std::shared_ptr<AgentNet>& net, unsigned long pid) {
    std::lock_guard<std::mutex> g(net->lock);
    for (auto it = net->browsers.begin(); it != net->browsers.end();) {
        if (WaitForSingleObject(it->second, 0) == WAIT_TIMEOUT) {
            ++it;
            continue;
        }
        CloseHandle(it->second);
        it = net->browsers.erase(it);
    }
    if (net->browsers.count(pid)) return;
    if (HANDLE held = OpenProcess(SYNCHRONIZE, FALSE, pid)) net->browsers[pid] = held;
}

void agent_net_allow_local(const std::shared_ptr<AgentNet>& net, bool on) {
    net->local_ok = on;
    std::lock_guard<std::mutex> g(net->lock);
    if (on) net->refused.clear();
}

bool agent_net_refused(const std::shared_ptr<AgentNet>& net, const std::wstring& target, uint64_t since) {
    std::lock_guard<std::mutex> g(net->lock);
    auto it = net->refused.find(target);
    return it != net->refused.end() && it->second >= since;
}

#ifdef WVSHIM_TEST
extern "C" {

void wv_test_agent_name(const uint16_t* host, const uint16_t* addresses) {
    std::lock_guard<std::mutex> g(test_lock);
    test_names[reinterpret_cast<const wchar_t*>(host)] = reinterpret_cast<const wchar_t*>(addresses);
}

void wv_test_agent_proxy(const uint16_t* proxies, const uint16_t* bypass) {
    std::lock_guard<std::mutex> g(test_lock);
    test_proxy_set = proxies != nullptr;
    test_proxy = proxies ? reinterpret_cast<const wchar_t*>(proxies) : L"";
    test_bypass = bypass ? reinterpret_cast<const wchar_t*>(bypass) : L"";
}

int32_t wv_test_agent_port(void) {
    std::lock_guard<std::mutex> g(nets_lock);
    return nets.empty() ? 0 : nets.begin()->second->port;
}

int32_t wv_test_agent_address(const uint16_t* address) {
    WSADATA data;
    std::vector<Address> found;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return -1;
    look_up_text(reinterpret_cast<const wchar_t*>(address), AI_NUMERICHOST, &found);
    return found.empty() ? -1 : found[0].local ? 1 : 0;
}

}  // extern "C"
#endif
