// Enhanced file_async_service_slots (00081cd0), P0037: no slot is left waiting for a read buffer that is free.
//
// B0208: the slot sweep (00081d20) visits the ring from its head once. A slot in state 3 with no compressed read
// buffer free stays there; slots after it finish their jobs in the same sweep and put their buffers back. The
// waiting slot is not visited again, and buffer release wakes nobody: the thread waits for its next event, and
// when every other slot has finished (state 5, retired only behind the head) there is none. The boot flow then
// waits for those reads forever. It needs the ring's head to finish reading after the slots behind it, which an
// out-of-order completing file system makes common (the native one completes host reads in parallel).
//
// Here, after the faithful sweep and fill, the sweep runs again while a slot is waiting for a buffer and one is
// free. Each extra sweep gives a waiting slot it reaches a buffer; one where none of the waiting slots moves on
// (the sweep stops before them, as it does on a paused device) ends the retry, as nothing would change.
#include "engine/io/file_async.h"

namespace d1::engine {

namespace {
int free_buffers(const FileAsyncDevice* d) {
    int n = 0;
    for (void* b : d->read_buffers) n += b != nullptr;
    return n;
}
// The slots of the ring waiting in state 3 for a read buffer, as a mask of slot indices.
uint32_t waiting_slots(const FileAsyncDevice* d) {
    uint32_t m = 0;
    for (int i = 0; i < d->count; ++i) {
        const int k = (d->head + i) % d->slot_capacity;
        if (d->slots[k].state == 3 && d->slots[k].buffer == nullptr) m |= 1u << k;
    }
    return m;
}
}  // namespace

D1_GAME_ABI bool file_async_service_slots_enhanced(FileAsyncDevice* d) {
    if (d->enabled) {
        do {
            file_async_advance_slots(d);
            file_async_fill_slots(d);
            for (uint32_t w = waiting_slots(d); w && free_buffers(d); w = waiting_slots(d)) {  // P0037
                file_async_advance_slots(d);
                if ((waiting_slots(d) & w) == w) break;  // (none of them moved on: the sweep stopped short, paused)
            }
            if (d->count == d->slot_capacity) break;
        } while (d->pending_count != 0);
    }
    return false;
}
D1_ENHANCED(00081cd0, file_async_service_slots_enhanced);

}  // namespace d1::engine
