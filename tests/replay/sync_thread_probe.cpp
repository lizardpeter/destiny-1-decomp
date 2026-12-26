#include "d1/image.h"

// Both calls use the test's thread-relative slots, backed by its own arena.
namespace d1 {
void* guest_thread_pointer() { return __builtin_thread_pointer(); }
}
extern "C" void* sync_thread_base() { return d1::guest_thread_pointer(); }
