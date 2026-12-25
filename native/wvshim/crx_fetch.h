// Internal to wvshim: the download of a Chrome Web Store package (crx_fetch.cpp), behind
// wv_crx_fetch. It makes its own WinHTTP requests, with no cookies and no WebView2 object, so it
// may run on any thread. The scripted transport of the test build (wv_test_fetch_answer) takes the
// place of WinHTTP there and opens no socket.
#ifndef WVSHIM_CRX_FETCH_H
#define WVSHIM_CRX_FETCH_H

#include <cstdint>

namespace fetch {

// The download's outcome; the numbers are WV_FETCH_* in wvshim.h.
enum class Outcome : int32_t {
    Ok = 0,
    Refused = 1,
    TooBig = 2,
    TimedOut = 3,
    Certificate = 4,
    Failed = 5,
    Cancelled = 6,
    File = 7,
    RateLimited = 8,
};

// The most body bytes a package may have, and the time the whole download may take.
constexpr uint64_t kMaxBytes = 104857600;
constexpr uint64_t kDeadlineMs = 60000;

}  // namespace fetch

#endif
