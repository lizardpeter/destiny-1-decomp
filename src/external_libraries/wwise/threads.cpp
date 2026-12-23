// Wwise's threads and what wakes them (include/external_libraries/wwise/threads.h). Verified by
// tests/replay/verify_wwise_threads.py. The names are made up (records/names.tsv).
#include "external_libraries/wwise/threads.h"

namespace d1::wwise {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
int32_t on(uint64_t va, void* object) { return call<D1_GAME_ABI int32_t(void*)>(va)(object); }
constexpr uint64_t kMutexattrInit = 0x012ab2c0, kMutexattrSettype = 0x012ab2d0, kMutexattrDestroy = 0x012ab2e0,
                   kMutexInit = 0x012ab130, kMutexDestroy = 0x012ab2f0, kMutexLock = 0x012ab110, kMutexUnlock = 0x012ab120,
                   kPosixMutexLock = 0x012ab500, kPosixMutexUnlock = 0x012ab510, kCondattrInit = 0x012ac0f0,
                   kCondattrDestroy = 0x012ac100, kCondInit = 0x012abf30, kCondDestroy = 0x012abf40, kCondWait = 0x012abf50,
                   kCondBroadcast = 0x012abf60, kCondSignal = 0x012ac120, kPosixSelf = 0x012ac0e0, kUsleep = 0x012ac110,
                   kThreadJoin = 0x012ab450, kThreadSelf = 0x012ab3d0, kTime = 0x012aaa00;
constexpr uint64_t kAttrInit = 0x012ab3f0, kAttrStack = 0x012ab400, kAttrDetach = 0x012abf70, kAttrInherit = 0x012ab410,
                   kAttrAffinity = 0x012abf80, kAttrPolicy = 0x012abf90, kAttrGetPriority = 0x012abfa0,
                   kAttrSetPriority = 0x012ab420, kThreadCreate = 0x012ab430, kAttrDestroy = 0x012ab440;
constexpr uint64_t kEventCreate = 0x012ab350, kEventDelete = 0x012ab360, kEventSet = 0x012ab380;
constexpr int kRecursive = 2;
constexpr uint32_t kSuccess = 1, kFail = 2;

template <class R>
R virtual_call(IoThread* d, size_t offset) {
    return reinterpret_cast<D1_GAME_ABI R (*)(IoThread*)>(d->vtable[offset / 8])(d);
}
int32_t mutex_init(uint64_t* m, void* attributes, const char* name) {
    return call<D1_GAME_ABI int32_t(uint64_t*, void*, const char*)>(kMutexInit)(m, attributes, name);
}
int32_t cond_init(uint64_t* c, void* attributes, const char* name) {
    return call<D1_GAME_ABI int32_t(uint64_t*, void*, const char*)>(kCondInit)(c, attributes, name);
}
void cond_wait(uint64_t* c, uint64_t* m) { call<D1_GAME_ABI int32_t(uint64_t*, uint64_t*)>(kCondWait)(c, m); }
void event_create(AudioThread* t, uint64_t name) {
    call<D1_GAME_ABI int32_t(uint64_t*, const char*, uint32_t, uint64_t, void*)>(kEventCreate)(
        &t->event, &image_global<const char>(name), 0x20, 0, nullptr);
}
void event_set(uint64_t e) { call<D1_GAME_ABI int32_t(uint64_t, uint64_t)>(kEventSet)(e, 1); }
void join(uint64_t thread) { call<D1_GAME_ABI int32_t(uint64_t, void**)>(kThreadJoin)(thread, nullptr); }
}  // namespace

// ---- any thread of Wwise's
D1_GAME_ABI void thread_create(ThreadMain* entry, void* arg, const ThreadSettings* settings, uint64_t* handle, const char* name) {
    void* a;
    on(kAttrInit, &a);
    call<D1_GAME_ABI int32_t(void**, uint64_t)>(kAttrStack)(&a, settings->stack);
    call<D1_GAME_ABI int32_t(void**, int32_t)>(kAttrDetach)(&a, 0);
    call<D1_GAME_ABI int32_t(void**, int32_t)>(kAttrInherit)(&a, 0);
    call<D1_GAME_ABI int32_t(void**, uint64_t)>(kAttrAffinity)(&a, settings->affinity);
    const auto policy = call<D1_GAME_ABI int32_t(void**, int32_t)>(kAttrPolicy);
    if (policy(&a, settings->policy) != 0) policy(&a, 1);
    if (uint32_t(settings->priority) - 0x100u <= 0x1ffu) {
        int32_t priority[2];
        call<D1_GAME_ABI int32_t(void**, int32_t*)>(kAttrGetPriority)(&a, priority);
        priority[0] = settings->priority;
        call<D1_GAME_ABI int32_t(void**, const int32_t*)>(kAttrSetPriority)(&a, priority);
    }
    const int32_t r = call<D1_GAME_ABI int32_t(uint64_t*, void**, ThreadMain*, void*, const char*)>(kThreadCreate)(
        handle, &a, entry, arg, name);
    on(kAttrDestroy, &a);
    if (r != 0 || *handle == 0) *handle = 0;
}
D1_FAITHFUL(0121db90, thread_create);

// ---- the stream manager's I/O thread
D1_GAME_ABI void task_waits(StreamTask* t) { t->waiting = call<D1_GAME_ABI uint64_t()>(kPosixSelf)(); }
D1_FAITHFUL(00f27d30, task_waits);

D1_GAME_ABI uint32_t io_thread_start(IoThread* d, const ThreadSettings* settings) {
    void *ma, *ca;
    on(kMutexattrInit, &ma);
    on(kCondattrInit, &ca);
    if (mutex_init(&d->done_lock, &ma, nullptr) != 0 || cond_init(&d->done, &ca, nullptr) != 0) return kFail;
    on(kMutexattrDestroy, &ma);
    on(kCondattrDestroy, &ca);
    void *mb, *cb;
    on(kMutexattrInit, &mb);
    call<D1_GAME_ABI int32_t(void**, int32_t)>(kMutexattrSettype)(&mb, kRecursive);
    on(kCondattrInit, &cb);
    if (mutex_init(&d->lock, &mb, nullptr) != 0 || cond_init(&d->wake, &cb, nullptr) != 0) return kFail;
    on(kMutexattrDestroy, &mb);
    on(kCondattrDestroy, &cb);
    d->manual_waiting = 0;
    d->automatic = 0;
    d->transfers = 0;
    d->run = 1;
    game_function<decltype(thread_create)>(0x0121db90)(game_function<ThreadMain>(0x00f27f10), d, settings, &d->thread,
                                                       &image_global<const char>(0x016b23ac));
    return d->thread ? kSuccess : kFail;
}
D1_FAITHFUL(00f27dc0, io_thread_start);

D1_GAME_ABI void* io_thread_main(IoThread* d) {
    virtual_call<void>(d, 0x20);
    for (;;) {
        on(kPosixMutexLock, &d->lock);
        bool work;
        while (!(work = d->transfers < d->max_transfers &&
                        (d->manual_waiting != 0 || (d->automatic != 0 && d->no_memory == 0))) &&
               d->run != 0)
            cond_wait(&d->wake, &d->lock);
        const bool run = work && d->run != 0;
        on(kPosixMutexUnlock, &d->lock);
        if (!run) {
            if (virtual_call<bool>(d, 0x18)) return nullptr;
            call<D1_GAME_ABI int32_t(uint32_t)>(kUsleep)(100000);
        }
        virtual_call<void>(d, 0x10);
    }
}
D1_FAITHFUL(00f27f10, io_thread_main);

D1_GAME_ABI void io_thread_stop(IoThread* d) {
    if (d->lock) {
        on(kMutexLock, &d->lock);
        d->run = 0;
        on(kCondSignal, &d->wake);
        on(kMutexUnlock, &d->lock);
    }
    if (d->thread) {
        join(d->thread);
        d->thread = 0;
    }
    if (d->lock) on(kMutexDestroy, &d->lock), d->lock = 0;
    if (d->wake) on(kCondDestroy, &d->wake), d->wake = 0;
    if (d->done_lock) on(kMutexDestroy, &d->done_lock), d->done_lock = 0;
    if (d->done) on(kCondDestroy, &d->done), d->done = 0;
}
D1_FAITHFUL(00f27fd0, io_thread_stop);

D1_GAME_ABI void io_manual_add(IoThread* d) {
    on(kPosixMutexLock, &d->lock);
    if (d->manual_waiting++ == 0) on(kCondSignal, &d->wake);
    on(kPosixMutexUnlock, &d->lock);
}
D1_FAITHFUL(00f28090, io_manual_add);

D1_GAME_ABI void io_manual_remove(IoThread* d) {
    on(kPosixMutexLock, &d->lock);
    --d->manual_waiting;
    on(kPosixMutexUnlock, &d->lock);
}
D1_FAITHFUL(00f280d0, io_manual_remove);

D1_GAME_ABI void io_automatic_add(IoThread* d) {
    on(kPosixMutexLock, &d->lock);
    if (d->automatic++ == 0 && d->no_memory == 0) on(kCondSignal, &d->wake);
    on(kPosixMutexUnlock, &d->lock);
}
D1_FAITHFUL(00f28100, io_automatic_add);

D1_GAME_ABI void io_automatic_remove(IoThread* d) {
    on(kPosixMutexLock, &d->lock);
    --d->automatic;
    on(kPosixMutexUnlock, &d->lock);
}
D1_FAITHFUL(00f28150, io_automatic_remove);

// (the callers hold the lock)
D1_GAME_ABI void io_memory_freed(IoThread* d) {
    if (d->no_memory == 0) return;
    d->no_memory = 0;
    if (d->automatic != 0) on(kCondSignal, &d->wake);
}
D1_FAITHFUL(00f28180, io_memory_freed);

D1_GAME_ABI void io_transfer_ended(IoThread* d) {
    on(kPosixMutexLock, &d->lock);
    --d->transfers;
    on(kCondSignal, &d->wake);
    on(kPosixMutexUnlock, &d->lock);
}
D1_FAITHFUL(00f281e0, io_transfer_ended);

D1_GAME_ABI void io_wait_for_task(IoThread* d, StreamTask* t) {
    on(kMutexLock, &d->done_lock);
    while (*const_cast<volatile uint64_t*>(&t->waiting) != 0) cond_wait(&d->done, &d->done_lock);
    on(kMutexUnlock, &d->done_lock);
}
D1_FAITHFUL(00f28220, io_wait_for_task);

D1_GAME_ABI void io_task_done(IoThread* d, StreamTask* t) {
    on(kMutexLock, &d->done_lock);
    t->waiting = 0;
    on(kCondBroadcast, &d->done);
    on(kMutexUnlock, &d->done_lock);
}
D1_FAITHFUL(00f28280, io_task_done);

// ---- the audio thread
D1_GAME_ABI void* audio_thread_main(AudioThread* t) {
    image_global<uint64_t>(kAudioThreadSelf) = call<D1_GAME_ABI uint64_t()>(kThreadSelf)();
    image_global<int32_t>(kAudioThreadStarted) = int32_t(call<D1_GAME_ABI int64_t(int64_t*)>(kTime)(nullptr));
    do
        call<D1_GAME_ABI void(CommandQueue*)>(0x00ebc4d0)(image_global<CommandQueue*>(kCommandQueue));  // a round
    while (*const_cast<volatile uint8_t*>(&t->stop) == 0);
    return nullptr;
}
D1_FAITHFUL(00f03290, audio_thread_main);

D1_GAME_ABI uint32_t audio_thread_start(AudioThread* t) {
    event_create(t, 0x016b1d3c);
    t->stop = 0;
    uint64_t& handle = image_global<uint64_t>(kAudioThreadHandle);
    game_function<decltype(thread_create)>(0x0121db90)(game_function<ThreadMain>(0x00f03290), t,
                                                       &image_global<ThreadSettings>(kAudioThreadSettings), &handle,
                                                       &image_global<const char>(0x016b1d48));
    if (!handle) return kFail;
    call<D1_GAME_ABI void()>(0x00f000f0)();
    return kSuccess;
}
D1_FAITHFUL(00f032e0, audio_thread_start);

D1_GAME_ABI void audio_thread_stop(AudioThread* t) {
    t->stop = 1;
    uint64_t& handle = image_global<uint64_t>(kAudioThreadHandle);
    if (handle) {
        event_set(t->event);
        join(handle);
        handle = 0;
    }
    call<D1_GAME_ABI int32_t(uint64_t)>(kEventDelete)(t->event);
    t->event = 0;
    event_create(t, 0x016b1d59);
}
D1_FAITHFUL(00f03350, audio_thread_stop);

D1_GAME_ABI void command_queue_create(CommandQueue* q) {
    void* a;
    on(kMutexattrInit, &a);
    call<D1_GAME_ABI int32_t(void**, int32_t)>(kMutexattrSettype)(&a, kRecursive);
    mutex_init(&q->lock, &a, nullptr);
    on(kMutexattrDestroy, &a);
    *reinterpret_cast<uint64_t*>(q->ring_00 + 8) = 0;
    *reinterpret_cast<uint64_t*>(q->ring_00) = 0;
    q->ring_full = 0;
    q->read_block = q->read_offset = q->write_block = q->write_offset = 0;
    q->drain = 0;
    q->zero_34 = q->zero_50 = q->zero_54 = q->zero_58 = q->zero_80 = q->zero_84 = q->zero_88 = 0;
    q->frame = q->batches = 0;
    q->batches_done = 0;
    call<D1_GAME_ABI void(AudioThread*)>(0x00f03260)(&q->thread);
    const char* no_name = &image_global<const char>(0x012ad038);
    mutex_init(&q->drained_lock, nullptr, no_name);
    cond_init(&q->drained_wake, nullptr, no_name);
    q->zero_d0 = 0;
    q->zero_d8 = 0;
}
D1_FAITHFUL(00ebb960, command_queue_create);

D1_GAME_ABI void command_queue_destroy(CommandQueue* q) {
    on(kCondDestroy, &q->drained_wake);
    on(kMutexDestroy, &q->drained_lock);
    on(kMutexDestroy, &q->lock);
}
D1_FAITHFUL(00ebba90, command_queue_destroy);

// The game's commands up to here belong together: the audio thread carries them out before its next frame.
D1_GAME_ABI uint32_t command_queue_end_batch(CommandQueue* q) {
    on(kMutexLock, &q->lock);
    if (q->read_block == q->write_block && q->read_offset == q->write_offset && q->ring_full == 0) {
        on(kMutexUnlock, &q->lock);
        return 1;
    }
    alignas(8) uint16_t command[4];
    command[1] = 0;
    command[0] = 8;
    game_function<decltype(command_queue_put)>(0x00ebc3a0)(q, command, 8);
    ++q->batches;
    on(kMutexUnlock, &q->lock);
    call<D1_GAME_ABI void(AudioThread*)>(0x000f5be0)(&q->thread);
    return 1;
}
D1_FAITHFUL(00ebc300, command_queue_end_batch);

// Under the queue's lock. A full queue waits for the audio thread to empty it. (The original waits on a condition
// variable whose mutex it has just let go: the wait fails at once, and it goes round until there is room.)
D1_GAME_ABI uint32_t command_queue_put(CommandQueue* q, uint16_t* command, uint32_t size) {
    constexpr uint32_t kNoMemory = 0x34, kTooLarge = 0x51;
    command[0] = uint16_t(size);
    const auto put = call<D1_GAME_ABI uint32_t(void*, const void*, uint32_t)>(0x00ecaca0);
    uint32_t r = put(q->ring_00, command, size);
    while (r == kNoMemory) {
        if (call<D1_GAME_ABI uint32_t()>(0x00084e50)() < size) return kTooLarge;
        on(kMutexLock, &q->drained_lock);
        q->drained = 0;
        on(kMutexUnlock, &q->drained_lock);
        q->drain = 1;
        on(kMutexUnlock, &q->lock);
        call<D1_GAME_ABI void(AudioThread*)>(0x000f5be0)(&q->thread);
        on(kMutexLock, &q->drained_lock);
        const uint8_t drained = q->drained;
        on(kMutexUnlock, &q->drained_lock);
        if (drained == 0) cond_wait(&q->drained_wake, &q->drained_lock);
        on(kMutexLock, &q->lock);
        r = put(q->ring_00, command, size);
    }
    return r;
}
D1_FAITHFUL(00ebc3a0, command_queue_put);

}  // namespace d1::wwise
