#pragma once
// The mutexes and condition variables that middleware (Wwise, Havok and a few others) takes inline: every call of the
// console's in the executable, 1,120 of them, made a direct call of the PC's (host_sync.h, host_condition.h; P0123).
// The code around them stays the original; the table of the places is tools/lock_sites.py's.
#include <cstddef>
#include <cstdint>

namespace d1 {

struct LockSite {
    uint32_t at;       // the instruction, from the start of the image
    uint8_t jump;      // 1: a jump (the function's last call), 0: a call
    uint32_t console;  // the console import's stub it goes to
    uint8_t what;
};
extern const LockSite kLockSites[];
extern const size_t kLockSiteCount;

constexpr size_t kLockEntryBytes = 256;  // the entries' code, which must lie within 2 GB of the image
// Every site checked first, then pointed at the PC's function by way of `entries`. False, with nothing changed and
// *bad the site's address, if one isn't the instruction the table says.
bool lock_sites_to_pc(uint8_t* image, uint8_t* entries, uint32_t* bad);

}  // namespace d1
