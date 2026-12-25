// The goodnet:// scheme: the bundled pages, the answer to a request for one, and the rule for a
// navigation to one. The table is compiled in (pages_table.cmake writes pages_table.cpp);
// nothing is read from disk while goodnet runs.
#ifndef WVSHIM_CONTENT_PAGES_H
#define WVSHIM_CONTENT_PAGES_H

#include <cstddef>
#include <string>

// One file of the table: the host and path it answers for, its type and its bytes.
struct ContentAsset {
    const wchar_t* host;
    const wchar_t* path;
    const wchar_t* type;
    const unsigned char* data;
    size_t size;
};

extern const ContentAsset kContentAssets[];
extern const size_t kContentAssetCount;

struct ContentReply {
    int status;
    const wchar_t* type;
    const unsigned char* body;
    size_t size;
};

// The page a goodnet:// address names, or null. Host and path must match the table exactly,
// byte for byte: no escapes are decoded, case is kept, and a dot or a backslash is a different
// name. Only a query or a fragment is cut off, and it never becomes a path. The one exception is
// the settings page, which answers for goodnet://settings/<plain name>, with one slash at the end
// (a section's name or anything else the page reads as Appearance).
const ContentAsset* content_find(const std::wstring& url);

// Whether two goodnet addresses are the same, a trailing slash aside (WebView2 may add one).
bool content_same_address(const std::wstring& a, const std::wstring& b);

// Whether the address is a goodnet:// one (the scheme is matched without regard to case, so
// that anything that might be a goodnet page is kept away from the web).
bool content_is_goodnet(const std::wstring& url);

// The answer to a request for a goodnet:// address. trusted says the request is a goodnet page's
// own, or the document that the host's allowance started (the caller decides which: WebView2
// does not show a custom scheme's Sec-Fetch-Site). A table page is served (200) to a trusted
// request; everything else is 404 with the same headers and body as a missing name.
ContentReply content_reply(const std::wstring& url, bool trusted);

// The header block of an answer, one "name: value" per line with CRLF ends. It carries the
// policy on every answer, 404s included.
std::wstring content_headers(const ContentReply& reply);

#endif
