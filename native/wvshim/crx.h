// Internal: the CRX3 check of a Chrome Web Store package. It touches no file, network or WebView2, so any thread may run it.
#ifndef WVSHIM_CRX_H
#define WVSHIM_CRX_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace crx {

enum class Reason : int32_t {
    Ok = 0,
    NotCrx = 1,
    Changed = 2,
    OtherExtension = 3,
    NotSigned = 4,
};

struct Verdict {
    Reason reason = Reason::NotCrx;
    std::string id;          // the declared ID, set when ok
    std::string key_base64;  // the developer key as base64 SPKI, set when ok
    size_t archive_offset = 0;
};

// expected_id: the ID asked for, or null to accept any ID.
Verdict Verify(const uint8_t* bytes, size_t length, const char* expected_id);

}  // namespace crx

#endif
