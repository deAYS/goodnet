// Internal: the fixed read-only statements. iyi names one by its number (WV_SQLRO_*), so no SQL comes from outside.
#ifndef WVSHIM_SQLITE_RO_H
#define WVSHIM_SQLITE_RO_H

#include <cstddef>
#include <cstdint>

namespace sqlite_ro {

// The statement of a number: its SQL, its columns, whether it is paged (parameters 1 after-id, 2 limit), and the most
// UTF-16 units of a field. False for an unknown number.
bool statement(int32_t id, const char** sql, int* columns, bool* paged, size_t* cap);

}  // namespace sqlite_ro

#endif
