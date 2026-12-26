// Generic file request submission and result access. Proposed path and names (records/names.tsv).
#include <cstring>

#include "engine/io/file_platform.h"

namespace d1::engine {
namespace {
constexpr uint64_t kFileControlLock = 0x01ac4f18, kAsyncDevice = 0x01ac4be0;
constexpr uint16_t kNoRequest = 0xffff;
using Submit = D1_GAME_ABI uint16_t(float, int32_t, int32_t, uint32_t, uint32_t, uint64_t, uint32_t,
                                    uint32_t, uint64_t, int32_t, uint64_t, uint64_t);
using Prepare = D1_GAME_ABI void(float, FileRequest*, int32_t, int32_t, uint32_t, uint32_t, uint64_t,
                                 uint32_t, uint32_t, uint64_t, int32_t, int32_t, uint64_t, uint64_t);

FileObject* lookup_file(uint32_t file) {
    return game_function<D1_GAME_ABI FileObject*(uint32_t)>(0x0007d7a0)(file);
}
FileRequest* lookup_request(uint64_t id) {
    return game_function<D1_GAME_ABI FileRequest*(uint64_t)>(0x0007c280)(id);
}
void signal_worker() { game_function<D1_GAME_ABI void()>(0x00082a70)(); }

struct Guard {
    uint32_t lock;
    uint8_t acquired;
    uint8_t unknown_05[3];
};
static_assert(sizeof(Guard) == 8);
void enter(Guard& g) {
    game_function<D1_GAME_ABI void(Guard*, uint32_t)>(0x000f2e30)(&g, image_global<uint32_t>(kFileControlLock));
}
void leave(Guard& g) { game_function<D1_GAME_ABI void(Guard*)>(0x000f2e70)(&g); }
void save(uint64_t& state) { game_function<D1_GAME_ABI void(uint64_t*)>(0x0005a960)(&state); }
void restore(uint64_t& state) { game_function<D1_GAME_ABI void(uint64_t*)>(0x0005a970)(&state); }

uint32_t read_request(float delay, uint32_t file, uint64_t data, uint32_t offset, uint32_t size,
                      int32_t priority, uint64_t completion, uint64_t context, int32_t mode, bool lock) {
    uint64_t state;
    save(state);
    Guard g;
    if (lock) enter(g);
    const uint16_t id = game_function<Submit>(0x0007f970)(delay, 5, mode, UINT32_MAX, file, 0, offset, size,
                                                         data, priority, completion, context);
    if (id != kNoRequest) signal_worker();
    lookup_file(file);
    if (lock) leave(g);
    restore(state);
    return id;
}

uint32_t write_request(uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority,
                       uint64_t completion, uint64_t context) {
    uint64_t state;
    save(state);
    lookup_file(file);
    Guard g;
    enter(g);
    const uint16_t id = game_function<Submit>(0x0007f970)(0.0f, 6, 0, UINT32_MAX, file, 0, offset, size,
                                                         data, priority, completion, context);
    if (id) signal_worker();  // B0320: tests against zero, unlike reads and type 3
    leave(g);
    restore(state);
    return id;
}

// These words live in the unnamed parts of FileRequest and FileObject. Keep the packed fields
// byte-addressed; the incremented counters have natural alignment in their respective pools.
constexpr size_t kSecondary = 4;
constexpr size_t kResult = 0x26;
constexpr size_t kReferences = 4;
static_assert(offsetof(FileRequest, unknown_00) + kSecondary == 0x04);
static_assert(offsetof(FileRequest, unknown_32) + kResult == 0x58);
static_assert(offsetof(FileRequest, unknown_6c) == 0x6c && offsetof(FileRequest, done) == 0x14);
static_assert(offsetof(FileObject, unknown_0c) + kReferences == 0x10 && offsetof(FileObject, state) == 4);
uint32_t result_of(const FileRequest& r) {
    uint32_t result;
    std::memcpy(&result, r.unknown_32 + kResult, sizeof(result));
    return result;
}
bool ready(uint16_t id) {
    if (id == kNoRequest) return false;
    const FileRequest* r = lookup_request(id);
    if (!r) return false;
    const auto result = result_of(*r);
    if (!result || result == UINT32_MAX) return false;
    int32_t secondary;
    std::memcpy(&secondary, r->unknown_00 + kSecondary, sizeof(secondary));
    return r->file == -1 || secondary == -1;
}
}  // namespace

D1_GAME_ABI uint32_t file_submit_read(float delay, uint32_t file, uint64_t data, uint32_t offset,
                                      uint32_t size, int32_t priority) {
    return read_request(delay, file, data, offset, size, priority, 0, 0, 2, true);
}
D1_FAITHFUL(00083a80, file_submit_read);

D1_GAME_ABI uint32_t file_submit_read_unlocked(float delay, uint32_t file, uint64_t data, uint32_t offset,
                                               uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return read_request(delay, file, data, offset, size, priority, completion, context, 2, false);
}
D1_FAITHFUL(00083b70, file_submit_read_unlocked);

D1_GAME_ABI uint32_t file_submit_read_callback(float delay, uint32_t file, uint64_t data, uint32_t offset,
                                               uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return read_request(delay, file, data, offset, size, priority, completion, context, 2, true);
}
D1_FAITHFUL(00083c40, file_submit_read_callback);

D1_GAME_ABI uint32_t file_submit_read_mode3(float delay, uint32_t file, uint64_t data, uint32_t offset,
                                            uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return read_request(delay, file, data, offset, size, priority, completion, context, 3, true);
}
D1_FAITHFUL(00083d40, file_submit_read_mode3);

D1_GAME_ABI uint32_t file_submit_block_read(uint32_t file, uint64_t data, uint64_t metadata, uint32_t offset,
                                           uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    uint64_t state;
    save(state);
    const auto id = game_function<D1_GAME_ABI uint16_t(void*)>(0x00081c90)(&image_global<uint8_t>(kAsyncDevice));
    auto* refs = lookup_file(file)->unknown_0c + kReferences;
    __atomic_fetch_add(reinterpret_cast<uint32_t*>(refs), 1u, __ATOMIC_SEQ_CST);
    game_function<Prepare>(0x0007fd30)(0.0f, lookup_request(id), 5, 1, UINT32_MAX, file, metadata,
                                       offset, size, data, 3, priority, completion, context);
    lookup_file(file);
    restore(state);
    return id;
}
D1_FAITHFUL(00083e30, file_submit_block_read);

D1_GAME_ABI uint32_t file_submit_write(uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority) {
    return write_request(file, data, offset, size, priority, 0, 0);
}
D1_FAITHFUL(00083f70, file_submit_write);

D1_GAME_ABI uint32_t file_submit_write_callback(uint32_t file, uint64_t data, uint32_t offset, uint32_t size,
                                                int32_t priority, uint64_t completion, uint64_t context) {
    return write_request(file, data, offset, size, priority, completion, context);
}
D1_FAITHFUL(00084050, file_submit_write_callback);

D1_GAME_ABI int64_t file_query_platform_size(uint32_t file) {
    auto* obj = lookup_file(file);
    int32_t status = 0;
    return game_function<D1_GAME_ABI int64_t(uint32_t, int32_t*)>(0x000809f0)(obj->handle, &status);
}
D1_FAITHFUL(00084130, file_query_platform_size);

D1_GAME_ABI uint32_t file_submit_type3(uint32_t file) {
    Guard g;
    enter(g);
    const uint16_t id = game_function<Submit>(0x0007f970)(0.0f, 3, 0, UINT32_MAX, file, 0, 0, 0, 0, 5, 0, 0);
    if (id != kNoRequest) signal_worker();
    leave(g);
    return id;
}
D1_FAITHFUL(00084240, file_submit_type3);

D1_GAME_ABI void file_request_increment_counter(uint64_t request) {
    auto* count = lookup_request(request)->unknown_6c;
    __atomic_fetch_add(reinterpret_cast<uint32_t*>(count), 1u, __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(000842f0, file_request_increment_counter);

D1_GAME_ABI int32_t file_state_unchecked(uint32_t file) {
    return lookup_file(file)->state;
}
D1_FAITHFUL(00084750, file_state_unchecked);

D1_GAME_ABI int32_t file_state_checked(uint32_t file) {
    if (file == UINT32_MAX || !lookup_file(file)) return 0x11;
    return lookup_file(file)->state;
}
D1_FAITHFUL(00084760, file_state_checked);

D1_GAME_ABI uint32_t file_request_take_result(uint16_t request, uint64_t* bytes) {
    if (!ready(request)) return 0x12;
    auto& r = *lookup_request(request);
    const auto result = result_of(r);
    if (bytes) *bytes = r.done;
    if (result > 1) std::memset(r.unknown_32 + kResult, 0, sizeof(result));
    return result;
}
D1_FAITHFUL(000847a0, file_request_take_result);

D1_GAME_ABI bool file_request_result_ready(uint16_t request) {
    return ready(request);
}
D1_FAITHFUL(00084820, file_request_result_ready);

D1_GAME_ABI void file_request_get_bytes(uint64_t request, uint64_t* bytes) {
    *bytes = lookup_request(request)->done;
}
D1_FAITHFUL(00084870, file_request_get_bytes);

}  // namespace d1::engine
