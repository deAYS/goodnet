// Internal: the download of a Chrome Web Store package. Its own WinHTTP requests without cookies; any thread may run it.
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
