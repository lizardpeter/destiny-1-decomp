// file_async_service_slots (00081cd0): the "FILE ASYNC IO" thread's service of the file async device, once
// per pass of the thread (0007d580). While the device is enabled: sweep the slot ring, fill free slots from
// the pending list, until the ring is full or nothing is pending. Returns false (the low byte of rax; the
// caller does not use it).
// B0208: a slot waiting for a read buffer is passed over when the same sweep releases one later, and
// nothing wakes the thread for it again (enhanced/: P0037).
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/io/file_async.h"

namespace d1::engine {

D1_GAME_ABI bool file_async_service_slots(FileAsyncDevice* d) {
    if (d->enabled) {
        do {
            file_async_advance_slots(d);
            file_async_fill_slots(d);
            if (d->count == d->slot_capacity) break;
        } while (d->pending_count != 0);
    }
    return false;
}
D1_FAITHFUL(00081cd0, file_async_service_slots);

}  // namespace d1::engine
