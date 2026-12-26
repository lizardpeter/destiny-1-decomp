// FILE ASYNC IO thread, control event and locking. Proposed path and names (records/names.tsv).
#include <cstddef>

#include "d1/image.h"

namespace d1::engine {
namespace {
using WorkerMain = D1_GAME_ABI uint64_t();
struct Worker;
struct WorkerMethods {
    D1_GAME_ABI void (*start)(Worker*, WorkerMain*);
    D1_GAME_ABI void (*finish)(Worker*);
    void* unknown_10[2];
    D1_GAME_ABI bool (*stopping)(Worker*);
};
static_assert(offsetof(WorkerMethods, finish) == 8 && offsetof(WorkerMethods, stopping) == 0x20);
struct Worker {
    const WorkerMethods* methods;
};

struct Control {
    uint8_t active;
    uint8_t unknown_01[7];
    uint32_t lock, second_lock;
    uint32_t event;
    uint8_t unknown_14[4];
    Worker* worker;
    uint32_t registration;
    uint32_t unknown_24;
    uint64_t thread_id;
};
static_assert(offsetof(Control, lock) == 8 && offsetof(Control, second_lock) == 0xc);
static_assert(offsetof(Control, event) == 0x10 && offsetof(Control, worker) == 0x18);
static_assert(offsetof(Control, registration) == 0x20 && offsetof(Control, unknown_24) == 0x24);
static_assert(offsetof(Control, thread_id) == 0x28 && sizeof(Control) == 0x30);

struct FileGuard {
    uint32_t lock;
    uint8_t acquired;
    uint8_t unknown_05[3];
    int32_t count;
};
static_assert(offsetof(FileGuard, count) == 8);

using NoArgs = D1_GAME_ABI void();
using Getter = D1_GAME_ABI uint32_t();
using EventAction = D1_GAME_ABI void(uint32_t);
using LockOperation = D1_GAME_ABI void(uint32_t, int32_t);

Control& control() { return image_global<Control>(0x01ac4f10); }

uint32_t register_object(uint64_t va, uint64_t descriptor) {
    return game_function<D1_GAME_ABI uint32_t(const void*)>(va)(&image_global<uint8_t>(descriptor));
}

int32_t work_count() {
    return game_function<D1_GAME_ABI int32_t(const void*)>(0x0007c1e0)(&image_global<uint8_t>(0x01a23920));
}

void publish_thread(uint64_t id) {
    auto& current = control().thread_id;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    auto expected = __atomic_load_n(&current, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&current, &expected, id, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
}
}  // namespace

D1_GAME_ABI void file_async_control_init() {
    auto& c = control();
    c.registration = game_function<Getter>(0x000f6830)();
    c.lock = register_object(0x000f2bb0, 0x01904af0);
    c.second_lock = register_object(0x000f2bb0, 0x01904b10);
    c.worker = nullptr;
    c.event = register_object(0x000f5720, 0x01904b00);
    const auto link = game_function<D1_GAME_ABI void(uint64_t, uint32_t)>(0x000f4a60);
    // 000828a4 loads the two adjacent 32-bit ids in one register.
    link(c.lock | (uint64_t(c.second_lock) << 32), c.second_lock);
    if (game_function<D1_GAME_ABI void*()>(0x000b89f0)()) {
        const uint32_t primary = c.lock;
        link(primary, game_function<Getter>(0x000b8ee0)());
    }
    game_function<NoArgs>(0x000f6550)();
    c.unknown_24 = 0;
    game_function<D1_GAME_ABI void(NoArgs*)>(0x0005a970)(game_function<NoArgs>(0x00082900));
    c.active = 1;
}
D1_FAITHFUL(00082850, file_async_control_init);

D1_GAME_ABI void file_async_control_notify() {
    if (control().active) game_function<EventAction>(0x000f5900)(control().event);
}
D1_FAITHFUL(00082900, file_async_control_notify);

D1_GAME_ABI uint32_t file_async_control_lock_id() {
    return control().lock;
}
D1_FAITHFUL(00082920, file_async_control_lock_id);

D1_GAME_ABI void file_async_control_deactivate() {
    control().active = 0;
}
D1_FAITHFUL(00082940, file_async_control_deactivate);

D1_GAME_ABI void file_async_worker_attach(void* object) {
    if (auto* w = static_cast<Worker*>(object)) {
        control().worker = w;
        w->methods->start(w, game_function<WorkerMain>(0x000829c0));
    }
}
D1_FAITHFUL(00082960, file_async_worker_attach);

D1_GAME_ABI void file_async_worker_detach() {
    if (auto* w = control().worker) {
        w->methods->finish(w);
        control().worker = nullptr;
    }
}
D1_FAITHFUL(00082990, file_async_worker_detach);

D1_GAME_ABI uint64_t file_async_worker_main() {
    game_function<D1_GAME_ABI void(const char*)>(0x000f7990)(&image_global<char>(0x0160ff03));
    publish_thread(game_function<D1_GAME_ABI uint64_t()>(0x000f7c30)());
    for (;;) {
        auto* w = control().worker;
        if (w->methods->stopping(w)) break;
        game_function<NoArgs>(0x0007d580)();
        game_function<NoArgs>(0x00080960)();
    }
    publish_thread(UINT64_MAX);
    return 0;
}
D1_FAITHFUL(000829c0, file_async_worker_main);

D1_GAME_ABI void file_async_worker_signal() {
    if (control().worker) game_function<EventAction>(0x000f58d0)(control().event);
}
D1_FAITHFUL(00082a70, file_async_worker_signal);

D1_GAME_ABI void file_async_guard_enter(void* guard) {
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x000f2e30)(guard, control().lock);
    static_cast<FileGuard*>(guard)->count = work_count();
}
D1_FAITHFUL(00082c40, file_async_guard_enter);

D1_GAME_ABI void file_async_guard_leave(void* guard) {
    const int32_t current = work_count();
    if (current > static_cast<FileGuard*>(guard)->count) game_function<NoArgs>(0x00082a70)();
    game_function<D1_GAME_ABI void(void*)>(0x000f2e70)(guard);
}
D1_FAITHFUL(00082c70, file_async_guard_leave);

D1_GAME_ABI void file_io_services_init() {
    game_function<D1_GAME_ABI void(int32_t)>(0x000b86c0)(0);
    game_function<NoArgs>(0x0007cb10)();
    game_function<NoArgs>(0x00082850)();
}
D1_FAITHFUL(00082ca0, file_io_services_init);

D1_GAME_ABI void file_io_services_dispose() {
    game_function<NoArgs>(0x00082990)();
    game_function<NoArgs>(0x00082940)();
    game_function<NoArgs>(0x0007cd00)();
    game_function<NoArgs>(0x000b8a10)();
}
D1_FAITHFUL(00082cc0, file_io_services_dispose);

D1_GAME_ABI void file_io_devices_init() {
    game_function<NoArgs>(0x000b89b0)();
    game_function<NoArgs>(0x0006bb90)();
    game_function<NoArgs>(0x00081140)();
}
D1_FAITHFUL(00082cf0, file_io_devices_init);

D1_GAME_ABI void file_io_devices_dispose() {
    game_function<NoArgs>(0x000812f0)();
    game_function<NoArgs>(0x0006be00)();
}
D1_FAITHFUL(00082d10, file_io_devices_dispose);

D1_GAME_ABI void file_async_lock() {
    game_function<LockOperation>(0x000f2c60)(game_function<Getter>(0x00082920)(), 0);
}
D1_FAITHFUL(00083f30, file_async_lock);

D1_GAME_ABI void file_async_unlock_and_signal() {
    game_function<LockOperation>(0x000f2dc0)(game_function<Getter>(0x00082920)(), 0);
    game_function<NoArgs>(0x00082a70)();
}
D1_FAITHFUL(00083f50, file_async_unlock_and_signal);

}  // namespace d1::engine
