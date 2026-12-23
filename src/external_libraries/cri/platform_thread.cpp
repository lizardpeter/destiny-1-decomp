// CRIWARE's critical section, event and thread on the console's (include/external_libraries/cri/platform_thread.h). Verified
// by tests/replay/verify_middleware_thread.py. Names: records/names.tsv.
#include "external_libraries/cri/platform_thread.h"

namespace d1::cri {
namespace {
template <uint64_t kVa, class... A>
int32_t console(A... a) { return game_function<D1_GAME_ABI int32_t(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }

void complain(uint64_t message, int32_t error) {
    game_function<D1_GAME_ABI void(int32_t, const char*, int64_t)>(0x00e58390)(0, text(message), error);
}
bool good(int32_t error, uint64_t message) {
    if (error) complain(message, error);
    return error == 0;
}
void complain_priority() { game_function<D1_GAME_ABI void(int32_t, const char*)>(0x00e58290)(0, text(0x016cb41d)); }
void clear(void* p, int64_t bytes) { game_function<D1_GAME_ABI void(void*, int64_t)>(0x00e59130)(p, bytes); }
template <class T>
T* aligned(void* room) { return reinterpret_cast<T*>((reinterpret_cast<uint64_t>(room) + 7) & ~7ull); }
int32_t console_lock(uint64_t* m) { return console<0x012ab110>(m); }
int32_t console_unlock(uint64_t* m) { return console<0x012ab120>(m); }
int32_t console_mutex_end(uint64_t* m) { return console<0x012ab2f0>(m); }
}  // namespace

D1_GAME_ABI Mutex* mutex_create(void* room, int32_t bytes) {
    game_function<D1_GAME_ABI void()>(0x00e59300)();  // (keeps the module's version string)
    clear(room, bytes);
    uint64_t kind;
    if (!good(console<0x012ab2c0>(&kind), 0x016ad7f2)) return nullptr;
    auto* const m = aligned<Mutex>(room);
    const bool made = good(console<0x012abed0>(&kind, 1), 0x016ad82b) &&  // a thread that holds it inherits priority
                      good(console<0x012ab2d0>(&kind, 2), 0x016ad86b) &&  // recursive
                      good(console<0x012ab130, uint64_t*, uint64_t*, const char*>(&m->handle, &kind, nullptr), 0x016ad8a7);
    console<0x012ab2e0>(&kind);
    return made ? m : nullptr;
}
D1_FAITHFUL(00e59150, mutex_create);
D1_GAME_ABI void mutex_destroy(Mutex* m) {
    if (good(console_mutex_end(&m->handle), 0x016ad8dc)) clear(m, 8);
}
D1_FAITHFUL(00e59260, mutex_destroy);
D1_GAME_ABI void mutex_lock(Mutex* m) { good(console_lock(&m->handle), 0x016ad914); }
D1_FAITHFUL(00e592a0, mutex_lock);
D1_GAME_ABI void mutex_unlock(Mutex* m) { good(console_unlock(&m->handle), 0x016ad949); }
D1_FAITHFUL(00e592d0, mutex_unlock);

D1_GAME_ABI Event* event_create(void* room, int32_t bytes) {
    clear(room, bytes);
    auto* const e = aligned<Event>(room);
    if (!good(console<0x012ab130, uint64_t*, void*, const char*>(&e->mutex, nullptr, nullptr), 0x016cb31b)) return nullptr;
    if (!good(console<0x012abf30, uint64_t*, void*, const char*>(&e->condition, nullptr, nullptr), 0x016cb2af)) {
        good(console_mutex_end(&e->mutex), 0x016cb2e3);
        return nullptr;
    }
    e->set = 0;
    return e;
}
D1_FAITHFUL(00ffe380, event_create);
D1_GAME_ABI void event_destroy(Event* e) {
    good(console<0x012abf40>(&e->condition), 0x016cb27b);
    good(console_mutex_end(&e->mutex), 0x016cb2e3);
    clear(e, sizeof *e);
}
D1_FAITHFUL(00ffe420, event_destroy);
D1_GAME_ABI void event_wait(Event* e) {
    good(console_lock(&e->mutex), 0x016cb136);
    if (!e->set) good(console<0x012abf50>(&e->condition, &e->mutex), 0x016cb16b);  // (B0246: once, woken for nothing too)
    e->set = 0;
    good(console_unlock(&e->mutex), 0x016cb19f);
}
D1_FAITHFUL(00ffe480, event_wait);
D1_GAME_ABI void event_set(Event* e) {
    good(console_lock(&e->mutex), 0x016cb1d6);
    good(console<0x012abf60>(&e->condition), 0x016cb20b);
    e->set = 1;
    good(console_unlock(&e->mutex), 0x016cb244);
}
D1_FAITHFUL(00ffe500, event_set);

D1_GAME_ABI Thread* thread_create(void* room, int32_t bytes, int32_t stack, ThreadMain main, void* argument, const char* name, const ThreadConfig* config) {
    game_function<D1_GAME_ABI void()>(0x01002a40)();  // (keeps the module's version string)
    const int32_t priority = config ? config->priority : 0;
    if (priority && !good_priority(priority)) return complain_priority(), nullptr;
    clear(room, bytes);
    auto* const t = aligned<Thread>(room);
    t->main = main, t->argument = argument;
    if (!name) name = text(0x016cb4a2);
    uint64_t kind;
    if (!good(console<0x012ab3f0>(&kind), 0x016cb4ac)) return nullptr;
    const auto end = [&](Thread* r) { return console<0x012ab440>(&kind), r; };
    if (!good(console<0x012abf70>(&kind, 0), 0x016cb4e0)) return end(nullptr);
    if (!good(console<0x012ab400, uint64_t*, uint64_t>(&kind, stack > 0 ? uint64_t(stack) : 0x4000), 0x016cb51e)) return end(nullptr);
    if (priority) {
        if (!good(console<0x012ab410>(&kind, 0), 0x016cb55a)) return end(nullptr);
        if (!good(console<0x012ab420, uint64_t*, const int32_t*>(&kind, &priority), 0x016cb599)) return nullptr;  // (B0247: the attributes are lost)
    } else if (!good(console<0x012ab410>(&kind, 4), 0x016cb5d6)) {
        return end(nullptr);
    }
    if (config && config->cores && !good(console<0x012abf80, uint64_t*, uint64_t>(&kind, config->cores), 0x016cb615)) return nullptr;  // (B0247)
    const int32_t error = console<0x012ab430, uint64_t*, const uint64_t*, uint64_t, void*, const char*>(&t->handle, &kind, kImageBase + kThreadStart, t, name);
    return end(good(error, 0x016cb650) ? t : nullptr);
}
D1_FAITHFUL(00ffe590, thread_create);
D1_GAME_ABI void thread_destroy(Thread* t) {
    if (good(console<0x012ab450, uint64_t, void**>(t->handle, nullptr), 0x016cb350)) clear(t, sizeof *t);
}
D1_FAITHFUL(00ffe7b0, thread_destroy);
D1_GAME_ABI void thread_set_priority(Thread* t, int32_t priority) {
    if (!good_priority(priority)) return complain_priority();
    good(console<0x012ab3c0>(t->handle, priority), 0x016cb380);
}
D1_FAITHFUL(00ffe820, thread_set_priority);
D1_GAME_ABI int32_t thread_priority(Thread* t) {
    int32_t priority;
    return good(console<0x012acf40>(t->handle, &priority), 0x016cb3b3) ? priority : -1;
}
D1_FAITHFUL(00ffe860, thread_priority);
D1_GAME_ABI bool thread_set_cores(Thread* t, uint64_t cores) { return good(console<0x012ab470>(t->handle, cores), 0x016cb3e6); }
D1_FAITHFUL(00ffe8c0, thread_set_cores);

}  // namespace d1::cri
