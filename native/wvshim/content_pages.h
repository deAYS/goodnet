// The goodnet:// pages and the rule for going to one. They are compiled in (pages_table.cmake), never read from disk.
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

// The page a goodnet:// address names, or null. Host and path must match byte for byte: nothing is decoded.
// Only settings takes a plain name as its path (goodnet://settings/<section>).
const ContentAsset* content_find(const std::wstring& url);

// Whether two goodnet addresses are the same, a trailing slash aside (WebView2 may add one).
bool content_same_address(const std::wstring& a, const std::wstring& b);

// Whether the address is a goodnet:// one. Case does not count, so nothing like a goodnet page goes to the web.
bool content_is_goodnet(const std::wstring& url);

// The answer to a request. trusted: it is a goodnet page's own, or the document the host allowed (the caller decides).
// A page is served only to a trusted request; anything else gets the same 404 as a missing name.
ContentReply content_reply(const std::wstring& url, bool trusted);

// The headers of an answer, one "name: value" a line with CRLF. The policy is on each, 404s too.
std::wstring content_headers(const ContentReply& reply);

#endif
