// The probe for verify_downloadable_content.py: engine/platform/downloadable_content.cpp and the enhanced overrides
// (P0104). The manager, its five pools and what the handles name are made from the case's seed; the engine's small
// helpers run as they are, every other call out is answered by a stand-in that logs it ("sce ..." is the console's), and
// the whole state is compared after each run.
#include <strings.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/downloadable_content.h"
#include "file_device.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed, g_case;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
// A stand-in's answer: the case's and the question's own, whatever was asked before.
uint64_t answer(const char* what, uint64_t n) {
    uint64_t h = g_case * 0x9E3779B97F4A7C15ull + 99;
    for (; *what; ++what) h = (h ^ uint64_t(*what)) * 0x100000001B3ull;
    return ((h ^ h >> 29) * 0xBF58476D1CE4E5B9ull >> 33) % n;
}
int32_t error(const char* what) { return answer(what, 4) ? 0 : answer(what, 8) < 4 ? -5 : 7; }

constexpr int kElements = 100, kStride = 0x60;
struct State {
    ContentManager manager;
    ContentPoolHead heads[kContentKinds];
    ContentPoolBits used[kContentKinds];
    uint32_t bits[kContentKinds][kElements / 32 + 2];
    alignas(16) uint8_t entries[kContentKinds][kElements * kStride];
    ContentContainer apart[kContentKinds][kElements];  // (for entries whose header leads elsewhere)
    alignas(16) uint8_t object[0x180];                 // a job, or the progress
    char arena[16];
} g_state, g_after;
alignas(64) uint8_t g_table[0x4000 * 0x40];
const uint8_t* g_table_at = g_table;
uint8_t g_noise[sizeof(State)];
uint64_t g_bytes;

long at(const void* p) {
    const long d = long(static_cast<const uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_state));
    return p && d >= 0 && d < long(sizeof g_state) ? d : p ? -1 : -2;
}

ABI void* s_arena(uint32_t a, uint32_t b, uint64_t size, uint32_t c, const char* name, uint16_t* arena) {
    put("arena %x %x %llx %x '%s' %lx", a, b, (unsigned long long)size, c, name, at(arena));
    return *arena = 0x321, g_state.arena;
}
ABI void s_arena_end(uint32_t a) { put("arena end %x", a); }
ABI int32_t s_same(const char* a, const char* b) { return put("same '%s' '%s'", a, b), strcasecmp(a, b); }
ABI void* s_alloc(ContentManager* m, uint64_t a, uint64_t b, uint64_t size) {
    return put("alloc %lx %llx %llx %llx", at(m), (unsigned long long)a, (unsigned long long)b, (unsigned long long)size), g_state.object;
}
ABI void s_start(ContentManager* m, ContentTask* t) { put("start %lx %lx", at(m), at(t)); }
ABI int32_t s_container_state(const ContentContainer* c) { return put("state of %lx", at(c)), c->state ? c->state : c->users != 0; }
ABI void s_forget(ContentPool* p) { put("forget %lx", at(p)); }
ABI void s_path_init(FilePath* p) { put("path"), std::memset(p, 0, sizeof *p), p->name[0] = 'p'; }
ABI void s_path_init_at(FilePath* p, int32_t location) { put("path at %x", location), std::memset(p, 0, sizeof *p); }
ABI void s_path_downloads(ContentManager* m, FilePath* p) { put("downloads %lx '%s'", at(m), p->name), std::strcpy(p->name, "downloads"); }
ABI uint32_t s_may_delete(ContentManager* m) { return put("may delete? %lx", at(m)), 0xabc00 | uint32_t(answer("may delete", 3)); }
ABI uint32_t s_exists(FilePath* p) { return put("exists '%s'", p->name), 0xabc00 | uint32_t(answer("exists", 3)); }
ABI uint32_t s_delete(FilePath* p) { return put("delete '%.20s' %lx", p->name, at(p)), 0xabc00; }
ABI uint32_t s_wipe_asked(ContentManager* m, int32_t kind) { return put("wipe? %lx %d", at(m), kind), 0xabc00 | uint32_t(answer("wipe", 3)); }
ABI char* s_copy(char* out, const char* from, int64_t n) { return put("sce copy '%s' %lld", from, (long long)n), std::strncpy(out, from, size_t(n)); }
ABI char* s_path_text(const FilePath* p, char* out, int32_t n) {
    return put("text %lx %d", at(p), n), std::snprintf(out, size_t(n), "/download0/x%llu", (unsigned long long)answer("text", 99)), out;
}
ABI void s_progress(InstallProgress* p) { put("progress %lx %d", at(p), p->failed); }

ABI int32_t s_terminate() { return put("sce terminate"), 0; }
ABI int32_t s_initialize(const uint64_t* p) { return put("sce initialize %lx: %lx %llx", at(p), at(reinterpret_cast<void*>(p[0])), (unsigned long long)p[1]), error("initialize"); }
ABI int32_t s_open(int32_t* h, const void* options) { return put("sce open %d", options != nullptr), *h = 0x77, error("open"); }
ABI int32_t s_language(int32_t h, uint64_t mask) { return put("sce language %x %llx", h, (unsigned long long)mask), error("language"); }
ABI int32_t s_todo(int32_t h, uint32_t* list, uint32_t n, uint32_t* count) {
    put("sce todo %x %u %u", h, n, *count);
    for (uint32_t i = 0; i < n; ++i) list[i] = i;
    return *count = uint32_t(answer("todo", 5)), error("todo list");
}
ABI int32_t s_close(int32_t h) { return put("sce close %x", h), 0; }
ABI int32_t s_speed(int32_t h, int32_t* speed) { return put("sce speed %x %lx", h, at(speed)), *speed = 1, error("speed"); }
ABI int32_t s_speed_set(int32_t h, int32_t speed) { return put("sce set speed %x %d", h, speed), error("set speed"); }
ABI int32_t s_unmount(const char* point) { return put("sce unmount %.16s", point), 0; }
ABI int32_t s_mount(uint32_t label, const char* name, char* point) {
    return put("sce mount %x %lx %lx", label, at(name), at(point)), std::strcpy(point, "/addcont0"), 0;
}
ABI int32_t s_format(const char* point) { return put("sce format '%s'", point), 0; }
ABI int32_t s_folder_open(const char* path, int32_t flags, uint32_t mode) {
    static const int32_t r[] = {-1, 0, 5, int32_t(0x80020002)};
    return put("sce open folder '%s' %x %x", path, flags, mode), r[answer("folder", 4)];
}
ABI int32_t s_folder_close(int32_t f) { return put("sce close folder %x", f), 0; }
ABI int32_t s_mkdir(const char* path, uint32_t mode) { return put("sce mkdir '%s' %x", path, mode), 0; }
ABI int32_t s_space(const char* point, uint64_t* kib) {
    put("sce space %llx %llx", (unsigned long long)(point - &image_global<const char>(0)), (unsigned long long)*kib);
    return *kib = answer("space", 1ull << 31) << 24, error("space error");
}
ABI int32_t s_param(uint32_t id, int32_t* v) { return put("sce param %u", id), *v = int32_t(answer("sku", 6)), 0; }

uint32_t g_handle;  // a container's
void fresh(uint64_t seed, int which) {
    g_case = seed;
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    std::memcpy(static_cast<void*>(&g_state), g_noise, sizeof g_state);
    ContentManager& m = g_state.manager;
    static const int32_t busy[] = {0, 1, 3, 2};
    m.busy = busy[below(4)];
    for (uint8_t& l : m.listing) l = uint8_t(below(2) ? 0 : next());
    m.install.reset_asked = uint8_t(below(3) == 0 ? next() : 0);
    m.install.manager = which == 0 ? nullptr : &m;
    m.downloads_erased = 0;
    m.status.chunks_left = int32_t(below(3)) - 1;
    const int state_of = int(below(3));  // 0: all idle
    const int busy_at = int(below(kContentKinds * 40));
    for (int k = 0; k < kContentKinds; ++k) {
        ContentPool& p = m.pools[k];
        p.head = &g_state.heads[k];
        g_state.heads[k].used = &g_state.used[k];
        g_state.used[k].bits = g_state.bits[k];
        p.count = int32_t(below(4) ? below(kElements) : below(2) * 32);
        p.elements = g_state.entries[k];
        p.serial_at = 0x5c, p.stride = kStride, p.serial_mask = uint32_t(next());
        const bool many = below(2);
        p.number = many ? 0x40000000 | uint32_t(below(0xccc) * 5 + uint32_t(k)) | uint32_t(below(4)) << 14 : uint32_t(below(200) * 5 + uint32_t(k)) | uint32_t(below(4)) << 10;
        uint8_t* const record = g_table + uint64_t(p.number & (many ? 0x3fff : 0x3ff)) * 0x40;
        const bool apart = below(2);
        const uint8_t* const base = g_state.entries[k];
        const int32_t stride = kStride, mask = apart ? -1 : 0;
        std::memcpy(record + 0x10, &base, 8), std::memcpy(record + 0x30, &stride, 4), std::memcpy(record + 0x34, &mask, 4);
        const uint64_t density = 1 + below(5) * below(20);
        for (uint32_t& w : g_state.bits[k]) {
            w = 0;
            for (int i = 0; i < 32; ++i) w |= uint32_t(below(density) == 0) << i;
        }
        for (int i = 0; i < kElements; ++i) {
            uint8_t* const entry = g_state.entries[k] + i * kStride;
            auto* const c = apart ? &g_state.apart[k][i] : reinterpret_cast<ContentContainer*>(entry);
            c->state = c->users = 0;
            c->kind = int32_t(below(5));
            if (state_of == 1 && k * 40 + i == busy_at) (below(2) ? c->state : c->users) = int32_t(1 + below(5));
            if (which == 6 || which == 9) c->state = int32_t(below(6)), c->users = int32_t(below(3) == 0);
            std::snprintf(c->mount_point, sizeof c->mount_point, "/addcont%d", i);
            if (apart) {
                const uint64_t header = reinterpret_cast<uint64_t>(entry) - (which == 6 && below(4) == 0 ? 0 : reinterpret_cast<uint64_t>(c));
                std::memcpy(entry + 8, &header, 8);
            }
        }
    }
    const int k = int(below(kContentKinds));
    g_handle = content_handle(m.pools[k], int32_t(below(kElements)));
    image_global<ContentManager*>(0x01afab00) = &m;
    image_global<const uint8_t* const*>(0x01a238a0) = &g_table_at;
    if (which == 8) {
        auto* const t = reinterpret_cast<MountTask*>(g_state.object);
        t->container = g_handle, t->kind = int32_t(below(5));
    } else if (which == 9) {
        auto* const t = reinterpret_cast<RemoveTask*>(g_state.object);
        t->kind = below(3) ? kMarketplaceContent : int32_t(below(5));
        std::snprintf(t->path.name, sizeof t->path.name, "x%llu", (unsigned long long)below(99));
        t->container = t->kind != kMarketplaceContent && below(2) ? ~0u : g_handle;
    }
    g_bytes = 0x1234;
}
void run(int which, void* f) {
    State& s = g_state;
    static const char* const languages[] = {"en", "jpn", "de", "fr", "sp", "mx", "it", "kor", "cht", "chs", "pt", "pl", "xx", "PL", "De", ""};
    const char* const language = languages[below(16)];
    long result = 0;
    switch (which) {
    case 0: reinterpret_cast<ABI void (*)(ContentManager*)>(f)(&s.manager); break;
    case 1: reinterpret_cast<ABI void (*)()>(f)(); break;
    case 2: reinterpret_cast<ABI void (*)(StreamingInstall*, ContentStatus*, const char*)>(f)(&s.manager.install, &s.manager.status, language); break;
    case 3: result = at(reinterpret_cast<ABI void* (*)(void*, uint64_t, uint32_t)>(f)(below(9) ? s.object : nullptr, 0x140, uint32_t(next()))); break;
    case 4: case 5: result = reinterpret_cast<ABI uint8_t (*)(ContentManager*)>(f)(&s.manager); break;
    case 6: reinterpret_cast<ABI void (*)(ContentManager*, uint32_t)>(f)(&s.manager, g_handle); break;
    case 7: reinterpret_cast<ABI void (*)(StreamingInstall*)>(f)(&s.manager.install); break;
    case 8: case 9: result = reinterpret_cast<ABI uint8_t (*)(void*)>(f)(s.object); break;
    case 10: result = reinterpret_cast<ABI uint8_t (*)(uint64_t*)>(f)(&g_bytes); break;
    default: result = reinterpret_cast<ABI uint8_t (*)()>(f)(); break;
    }
    put("= %ld %llx", result, (unsigned long long)g_bytes);
}
}  // namespace

namespace d1 {
namespace file_device {
std::error_code make_directory(const char* name, bool empty) { return put("PC folder '%s' %d", name, empty), std::error_code{}; }
uint64_t free_kib() { return put("PC space"), 0x123456789; }
}  // namespace file_device
namespace engine::platform {
ABI void streaming_install_init_enhanced(ContentManager*);
ABI void streaming_install_shutdown_enhanced();
ABI void streaming_install_check_enhanced(StreamingInstall*, ContentStatus*, const char*);
ABI InstallProgress* install_progress_make_enhanced(InstallProgress*, uint64_t, uint8_t);
ABI uint8_t marketplace_content_list_enhanced(ContentManager*);
ABI uint8_t entitlements_list_enhanced(ContentManager*);
ABI void content_unmount_enhanced(ContentManager*, uint32_t);
ABI void content_empty_when_idle_enhanced(StreamingInstall*);
ABI uint8_t content_mount_run_enhanced(MountTask*);
ABI uint8_t content_remove_run_enhanced(RemoveTask*);
ABI uint8_t download_space_enhanced(uint64_t*);
ABI uint8_t sku_is_trial_enhanced();
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {
        (void*)s_arena, (void*)s_arena_end, (void*)s_same, (void*)s_alloc, (void*)s_start, (void*)s_forget, (void*)s_path_init, (void*)s_path_init_at,
        (void*)s_path_downloads, (void*)s_may_delete, (void*)s_exists, (void*)s_delete, (void*)s_wipe_asked, (void*)s_copy, (void*)s_path_text,
        (void*)s_terminate, (void*)s_initialize, (void*)s_open, (void*)s_language, (void*)s_todo, (void*)s_close, (void*)s_speed, (void*)s_speed_set,
        (void*)s_unmount, (void*)s_mount, (void*)s_format, (void*)s_folder_open, (void*)s_folder_close, (void*)s_mkdir, (void*)s_space, (void*)s_param,
        (void*)s_container_state, (void*)s_progress};
    return reinterpret_cast<uint64_t>(f[i]);
}
void probe_init() {
    g_seed = 7;
    for (uint8_t& b : g_noise) b = uint8_t(next());
}
// 0: the same; 1: another log; 2: another state
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)streaming_install_init, (void*)streaming_install_shutdown, (void*)streaming_install_check,
                                 (void*)install_progress_make, (void*)marketplace_content_list, (void*)entitlements_list, (void*)content_unmount,
                                 (void*)content_empty_when_idle, (void*)content_mount_run, (void*)content_remove_run, (void*)download_space, (void*)sku_is_trial};
    fresh(seed, which), run(which, reinterpret_cast<void*>(original[which]));
    g_first = g_log;
    std::memcpy(static_cast<void*>(&g_after), &g_state, sizeof g_state);
    fresh(seed, which), run(which, ours[which]);
    return g_first != g_log ? 1 : std::memcmp(&g_after, &g_state, sizeof g_state) != 0 ? 2 : 0;
}
// The walk by itself, against the engine's own two functions (000b9790 the first of a kind, 000b98e0 the next): the
// handles they give. 0: the same.
int probe_walk(const uint64_t* original, uint64_t seed, int kind) {
    fresh(seed, 7);
    struct Walk {
        ContentWalk w;
        const void *pool, *head;
    } theirs{};
    const ContentPool& pool = g_state.manager.pools[kind];
    ContentWalk ours;
    game_function<ABI void(ContentWalk*, const uint32_t*, int32_t)>(0x0008f550)(&ours, pool.head->used->bits, pool.count);
    uint32_t handle = reinterpret_cast<ABI uint32_t (*)(ContentManager*, int32_t, Walk*)>(original[0])(&g_state.manager, kind, &theirs);
    int left = kElements + 1;
    for (; ours.at < ours.count && left; content_walk_next(ours, pool), --left) {
        if (handle != content_handle(pool, ours.at)) return 1;
        handle = reinterpret_cast<ABI uint32_t (*)(ContentManager*, Walk*)>(original[1])(&g_state.manager, &theirs);
    }
    return handle != ~0u || !left || theirs.w.at != ours.at || theirs.w.word != ours.word;
}
// After probe_faithful of the same case: 1 if the state is what the original left, 2 if it is as it was before.
int probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)streaming_install_init_enhanced, (void*)streaming_install_shutdown_enhanced, (void*)streaming_install_check_enhanced,
                                 (void*)install_progress_make_enhanced, (void*)marketplace_content_list_enhanced, (void*)entitlements_list_enhanced,
                                 (void*)content_unmount_enhanced, (void*)content_empty_when_idle_enhanced, (void*)content_mount_run_enhanced,
                                 (void*)content_remove_run_enhanced, (void*)download_space_enhanced, (void*)sku_is_trial_enhanced};
    fresh(seed, which), run(which, ours[which]);
    const int same = std::memcmp(&g_after, &g_state, sizeof g_state) == 0;
    std::memcpy(static_cast<void*>(&g_after), &g_state, sizeof g_state);
    const std::string log = g_log;
    fresh(seed, which);
    g_log = log;
    return same | (std::memcmp(&g_after, &g_state, sizeof g_state) == 0) << 1;
}
// What the enhanced run left: the manager's busy, chunks_left, the install's manager and arena, buffer and size
int probe_left(int i) {
    const ContentManager& m = g_after.manager;
    return i == 0 ? m.busy : i == 1 ? m.status.chunks_left : i == 2 ? m.install.manager == &g_state.manager : i == 3 ? m.install.arena
         : i == 4 ? m.install.buffer == nullptr && m.install.buffer_size == 0 && m.install.reserved == 0 : m.install.reset_asked;
}
int probe_task_kind(int which) { return which == 8 ? reinterpret_cast<MountTask*>(g_after.object)->kind : reinterpret_cast<RemoveTask*>(g_after.object)->kind; }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
