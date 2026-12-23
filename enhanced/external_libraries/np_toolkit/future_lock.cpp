// P0118: the results of NP Toolkit have no lock and no condition variable: no thread of the toolkit's runs (P0106) that could
// complete one, so there is nobody to keep out or to wake. A wait for one has run out as it starts.
#include "external_libraries/np_toolkit/future_lock.h"

#include "os.h"

namespace d1::np_toolkit {

D1_GAME_ABI uint32_t signal_create_enhanced(Signal*) { return 0; }
D1_ENHANCED(00fd7db0, signal_create_enhanced);
D1_GAME_ABI uint32_t signal_destroy_enhanced(Signal*) { return 0; }
D1_ENHANCED(00fd7e70, signal_destroy_enhanced);
D1_GAME_ABI uint32_t signal_one_enhanced(Signal*) { return 0; }
D1_ENHANCED(00fd7ec0, signal_one_enhanced);
D1_GAME_ABI uint32_t signal_all_enhanced(Signal*) { return 0; }
D1_ENHANCED(00fd7ed0, signal_all_enhanced);
D1_GAME_ABI uint32_t signal_wait_enhanced(Signal*, uint32_t) { return kTimedOut; }
D1_ENHANCED(00fd7ee0, signal_wait_enhanced);
D1_GAME_ABI void future_wait_enhanced(Future*, uint32_t) { os::sleep_us(100); }
D1_ENHANCED(00fd8140, future_wait_enhanced);
D1_GAME_ABI uint32_t lock_create_enhanced(Lock*, const char*) { return 0; }
D1_ENHANCED(00fd82d0, lock_create_enhanced);
D1_GAME_ABI uint32_t lock_destroy_enhanced(Lock*) { return 0; }
D1_ENHANCED(00fd8310, lock_destroy_enhanced);
D1_GAME_ABI uint32_t lock_take_enhanced(Lock*) { return 0; }
D1_ENHANCED(00fd8350, lock_take_enhanced);
D1_GAME_ABI uint32_t lock_leave_enhanced(Lock*) { return 0; }
D1_ENHANCED(00fd8380, lock_leave_enhanced);
D1_GAME_ABI uint32_t lock_try_enhanced(Lock*) { return 0; }
D1_ENHANCED(00fd83b0, lock_try_enhanced);

}  // namespace d1::np_toolkit
