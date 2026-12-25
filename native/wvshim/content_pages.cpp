#include "content_pages.h"

#include <cwctype>

namespace {

const wchar_t kScheme[] = L"goodnet://";
const size_t kSchemeLength = sizeof(kScheme) / sizeof(kScheme[0]) - 1;

// What every goodnet address begins with, slashes or not (goodnet:settings is one too).
const wchar_t kNamePrefix[] = L"goodnet:";
const size_t kNamePrefixLength = sizeof(kNamePrefix) / sizeof(kNamePrefix[0]) - 1;

const wchar_t kPolicy[] =
    L"default-src 'none'; script-src 'self'; style-src 'self'; img-src data:; "
    L"connect-src 'none'; frame-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'";

const wchar_t kTypeNotFound[] = L"text/plain; charset=utf-8";
const unsigned char kNotFound[] = "Not found.";

// One name of a path: letters, digits, dots, dashes and underscores, and not made of dots only.
bool plain_name(const std::wstring& s, size_t from, size_t to) {
    if (from >= to) return false;
    bool dots = true;
    for (size_t i = from; i < to; i++) {
        wchar_t c = s[i];
        bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'.';
        if (!ok) return false;
        if (c != L'.') dots = false;
    }
    return !dots;
}

// Whether a path under the settings host is a plain one: "/", or names separated by slashes, with one
// slash at the end. Escapes, backslashes, dot names and empty parts are not, so they stay a 404.
bool settings_path(const std::wstring& path) {
    if (path == L"/") return true;
    std::wstring body = path;
    if (body.size() > 1 && body.back() == L'/') body.pop_back();
    if (body.size() < 2 || body[0] != L'/') return false;
    size_t start = 1;
    for (;;) {
        size_t end = body.find(L'/', start);
        if (end == std::wstring::npos) end = body.size();
        if (!plain_name(body, start, end)) return false;
        if (end == body.size()) return true;
        start = end + 1;
    }
}

}  // namespace

const ContentAsset* content_find(const std::wstring& url) {
    if (url.size() < kSchemeLength || url.compare(0, kSchemeLength, kScheme) != 0) return nullptr;
    std::wstring rest = url.substr(kSchemeLength);
    size_t cut = rest.find_first_of(L"?#");
    if (cut != std::wstring::npos) rest.resize(cut);
    size_t slash = rest.find(L'/');
    std::wstring host = slash == std::wstring::npos ? rest : rest.substr(0, slash);
    std::wstring path = slash == std::wstring::npos ? L"/" : rest.substr(slash);
    for (size_t i = 0; i < kContentAssetCount; i++) {
        const ContentAsset& asset = kContentAssets[i];
        if (host == asset.host && path == asset.path) return &asset;
    }
    // The settings page answers for every plain path: the section is in the address and the page reads it.
    if (host == L"settings" && settings_path(path)) {
        for (size_t i = 0; i < kContentAssetCount; i++) {
            const ContentAsset& asset = kContentAssets[i];
            if (host == asset.host && std::wstring(asset.path) == L"/") return &asset;
        }
    }
    return nullptr;
}

bool content_same_address(const std::wstring& a, const std::wstring& b) {
    std::wstring x = a.size() > 1 && a.back() == L'/' ? a.substr(0, a.size() - 1) : a;
    std::wstring y = b.size() > 1 && b.back() == L'/' ? b.substr(0, b.size() - 1) : b;
    return x == y;
}

bool content_is_goodnet(const std::wstring& url) {
    if (url.size() < kNamePrefixLength) return false;
    for (size_t i = 0; i < kNamePrefixLength; i++) {
        wchar_t c = static_cast<wchar_t>(std::towlower(url[i]));
        if (c != kNamePrefix[i]) return false;
    }
    return true;
}

ContentReply content_reply(const std::wstring& url, bool trusted) {
    const ContentAsset* asset = content_find(url);
    bool served = asset && trusted;
    if (served) return ContentReply{200, asset->type, asset->data, asset->size};
    return ContentReply{404, kTypeNotFound, kNotFound, sizeof(kNotFound) - 1};
}

std::wstring content_headers(const ContentReply& reply) {
    std::wstring headers = L"Content-Type: ";
    headers += reply.type;
    headers += L"\r\nX-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\nContent-Security-Policy: ";
    headers += kPolicy;
    headers += L"\r\nX-Frame-Options: DENY\r\n";
    return headers;
}
