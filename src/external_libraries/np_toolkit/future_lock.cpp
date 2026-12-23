// The lock and the condition variable of NP Toolkit's results on the console's
// (include/external_libraries/np_toolkit/future_lock.h). Verified by tests/replay/verify_middleware_thread.py. Names:
// records/names.tsv.
#include "external_libraries/np_toolkit/future_lock.h"

namespace d1::np_toolkit {
namespace {
template <uint64_t kVa, class... A>
uint32_t console(A... a) { return game_function<D1_GAME_ABI uint32_t(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }
bool failed(uint32_t r) { return int32_t(r) < 0; }
constexpr uint32_t kConsoleInvalid = 0x80020016, kConsoleBusy = 0x80020010, kConsoleTimedOut = 0x8002003c;
}  // namespace

D1_GAME_ABI uint32_t signal_create(Signal* s) {
    if (s->condition) return kAlreadyMade;
    if (const uint32_t r = lock_create(&s->lock, text(0x016c9a61)); failed(r)) return r;
    s->attributes = 0;
    uint32_t r = console<0x012ac0f0>(&s->attributes);  // scePthreadCondattrInit
    if (!failed(r)) {
        if (console<0x012abf30>(&s->condition, &s->attributes, text(0x016c9a74)) == 0) return 0;
        r = console<0x012ac100>(&s->attributes);  // (B0248: its result is given, a success, though there is no variable)
    }
    s->condition = 0, s->attributes = 0;
    lock_destroy(&s->lock);
    return r;
}
D1_FAITHFUL(00fd7db0, signal_create);
D1_GAME_ABI uint32_t signal_destroy(Signal* s) {
    uint32_t r = 0;
    if (s->attributes) r = console<0x012ac100>(&s->attributes);
    if (s->condition) r = console<0x012abf40>(&s->condition);
    lock_destroy(&s->lock);
    return r;
}
D1_FAITHFUL(00fd7e70, signal_destroy);
D1_GAME_ABI uint32_t signal_one(Signal* s) { return console<0x012ac120>(&s->condition); }
D1_FAITHFUL(00fd7ec0, signal_one);
D1_GAME_ABI uint32_t signal_all(Signal* s) { return console<0x012abf60>(&s->condition); }
D1_FAITHFUL(00fd7ed0, signal_all);
D1_GAME_ABI uint32_t signal_wait(Signal* s, uint32_t timeout_us) {
    const uint32_t r = timeout_us ? console<0x012acf30>(&s->condition, &s->lock.mutex, timeout_us) : console<0x012abf50>(&s->condition, &s->lock.mutex);
    return r == kConsoleTimedOut ? uint32_t(kTimedOut) : r;
}
D1_FAITHFUL(00fd7ee0, signal_wait);
D1_GAME_ABI void future_wait(Future* f, uint32_t timeout_us) {
    console<0x012ab3b0>(100);  // sceKernelUsleep
    if (timeout_us) signal_wait(&f->signal, timeout_us);
}
D1_FAITHFUL(00fd8140, future_wait);

D1_GAME_ABI uint32_t lock_create(Lock* l, const char* name) {
    if (l->mutex) return 0;
    const uint32_t r = console<0x012ab130, uint64_t*, void*, const char*>(&l->mutex, nullptr, name ? name : text(0x016c9acf));
    return failed(r) ? r : 0;
}
D1_FAITHFUL(00fd82d0, lock_create);
D1_GAME_ABI uint32_t lock_destroy(Lock* l) {
    if (!l->mutex) return 0;
    if (const uint32_t r = console<0x012ab2f0>(&l->mutex); failed(r)) return r;
    l->mutex = 0;
    return 0;
}
D1_FAITHFUL(00fd8310, lock_destroy);
D1_GAME_ABI uint32_t lock_take(Lock* l) {
    const uint32_t r = console<0x012ab110>(&l->mutex);
    return !r ? 0 : r == kConsoleInvalid ? kNoLock : kLockFailed;
}
D1_FAITHFUL(00fd8350, lock_take);
D1_GAME_ABI uint32_t lock_leave(Lock* l) {
    const uint32_t r = console<0x012ab120>(&l->mutex);
    return !failed(r) ? 0 : r == kConsoleInvalid ? kNoLock : kLockFailed;
}
D1_FAITHFUL(00fd8380, lock_leave);
D1_GAME_ABI uint32_t lock_try(Lock* l) {
    const uint32_t r = console<0x012ab300>(&l->mutex);
    return !failed(r) ? 0 : r == kConsoleBusy ? kBusy : r == kConsoleInvalid ? kNoLock : kLockFailed;
}
D1_FAITHFUL(00fd83b0, lock_try);

}  // namespace d1::np_toolkit
