// Internal to wvshim: the fixed read-only statements of sqlite_ro.cpp. iyi names a statement by
// its number (WV_SQLRO_* in wvshim.h); no SQL text comes from outside the shim.
#ifndef WVSHIM_SQLITE_RO_H
#define WVSHIM_SQLITE_RO_H

#include <cstddef>
#include <cstdint>

namespace sqlite_ro {

// The statement with this number: its SQL text, its column count, whether it takes the after-id and
// the limit as parameters 1 and 2, and the most UTF-16 units each of its fields may give (1024 for the
// text statements, a larger cap for the blob statement). False for a number with no statement.
bool statement(int32_t id, const char** sql, int* columns, bool* paged, size_t* cap);

}  // namespace sqlite_ro

#endif
