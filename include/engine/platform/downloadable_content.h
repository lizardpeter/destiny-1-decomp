// What the engine has installed besides the disc's own packages: "DLC containers" of five kinds, the console's streaming
// install (PlayGo), the free space for downloads and whether this is the trial. On the PC (P0104) the whole game is in
// the game folder: there is nothing left to install, no store's add-ons to mount, and downloads are files in the data
// folder. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "d1/image.h"
#include "engine/tag/tag_handle.h"

namespace d1::engine::platform {

enum ContentKind : int32_t {  // (the engine's names: "DLC Cache Containers" ...)
    kCacheContent,
    kCdnContent,          // downloaded by the game itself
    kMarketplaceContent,  // an add-on with files, from the console's store
    kPatchContent,
    kEntitlementContent,  // an add-on without files: only a key (0xE.......)
    kContentKinds
};
enum ContentState : int32_t { kContentIdle = 0, kContentMounted = 3, kContentRemoving = 5 };

struct ContentContainer {
    int32_t state;  // ContentState
    uint32_t key;
    uint8_t unknown_08[8];
    int32_t kind;    // +0x10
    uint32_t pad_14;
    uint8_t unknown_18[0x10];
    int32_t users;   // +0x28
    char label[0x14];        // +0x2c: the store's name for it (SceNpUnifiedEntitlementLabel)
    char mount_point[0x10];  // +0x40
    uint8_t unknown_50[8];
};
static_assert(offsetof(ContentContainer, label) == 0x2c && offsetof(ContentContainer, mount_point) == 0x40 && sizeof(ContentContainer) == 0x58);

struct ContentPoolBits {
    uint8_t unknown_00[0x10];
    const uint32_t* bits;  // +0x10: which elements are in use
};
struct ContentPoolHead {
    void* unknown_00;
    const ContentPoolBits* used;
};
// A pool of containers (the engine's tag pool: 00070530 makes it).
struct ContentPool {
    const ContentPoolHead* head;
    const uint8_t* elements;  // +0x08
    uint32_t unknown_10;
    int32_t count;            // +0x14
    uint32_t unknown_18;
    uint32_t serial_at, stride, serial_mask;  // +0x1c: an element's serial number, part of its handle
    uint8_t unknown_28[0xc];
    uint32_t number;          // +0x34: the pool's in the handle table
    uint8_t unknown_38[0x48];
};
static_assert(offsetof(ContentPool, serial_at) == 0x1c && offsetof(ContentPool, number) == 0x34 && sizeof(ContentPool) == 0x80);

#pragma pack(push, 4)
// The streaming install, at the manager's +0x1aca4.
struct StreamingInstall {
    struct ContentManager* manager;
    void* buffer;  // +0x08: with the next two, the console's ScePlayGoInitParams
    uint32_t buffer_size, reserved;
    uint16_t arena;  // +0x18: the buffer's
    uint8_t reset_asked;  // +0x1a: list everything anew
    uint8_t pad_1b;
};
static_assert(sizeof(StreamingInstall) == 0x1c);

struct ContentStatus {  // at the manager's +0x1ac60
    uint8_t unknown_00[0x30];
    int32_t chunks_left;  // +0x30: parts of the game still to be installed
    uint32_t unknown_34;
};

struct ContentManager {  // *01afab00
    uint8_t unknown_00[0x10];
    ContentPool pools[kContentKinds];  // +0x10
    uint8_t unknown_290[0x1aa48 - 0x290];
    int32_t busy;                      // +0x1aa48: 0 no, 1 being emptied, 3 listing
    uint8_t listing[kContentKinds];    // +0x1aa4c
    uint8_t wipe_asked[kContentKinds];  // +0x1aa51
    uint8_t unknown_1aa56[0x1ac60 - 0x1aa56];
    ContentStatus status;              // +0x1ac60
    uint8_t unknown_1ac98[0x1aca3 - 0x1ac98];
    uint8_t downloads_erased;          // +0x1aca3
    StreamingInstall install;          // +0x1aca4
};
#pragma pack(pop)
static_assert(offsetof(ContentManager, busy) == 0x1aa48 && offsetof(ContentManager, wipe_asked) == 0x1aa51);
static_assert(offsetof(ContentManager, status) == 0x1ac60 && offsetof(ContentManager, install) == 0x1aca4);
static_assert(offsetof(ContentManager, downloads_erased) == 0x1aca3);

struct FilePath {  // the engine's (00087ad0)
    char name[0x100];
    int32_t location;
    uint32_t flags;
};

struct ContentTask {  // the manager's jobs (000bdd20 makes one, 000baa20 starts it)
    const void* functions;
    uint8_t unknown_08[0x10];
    uint32_t error;       // +0x18
    uint32_t pad_1c;
    uint32_t unknown_20;  // +0x20: two events
    uint16_t unknown_24, unknown_26;
    uint32_t unknown_28;
    uint16_t unknown_2c, unknown_2e;
    uint8_t unknown_30[8];
};
static_assert(sizeof(ContentTask) == 0x38);
struct ListMarketplaceTask {
    ContentTask task;
    void* found;             // +0x38
    uint32_t key_kind;       // +0x40
    uint32_t key;            // +0x44
    uint32_t at, count;      // +0x48
    uint8_t label[0x14];     // +0x50
    uint8_t done;            // +0x64
    uint8_t pad_65[3];
};
static_assert(offsetof(ListMarketplaceTask, done) == 0x64 && sizeof(ListMarketplaceTask) == 0x68);
struct ListEntitlementsTask {
    ContentTask task;
    uint32_t service_label;  // +0x38
    uint32_t at, count;      // +0x3c
    uint32_t pad_44;
    void* found;             // +0x48
    uint8_t label[0x14];     // +0x50
    uint32_t key;            // +0x64
    uint8_t done;            // +0x68
    uint8_t pad_69[7];
};
static_assert(offsetof(ListEntitlementsTask, done) == 0x68 && sizeof(ListEntitlementsTask) == 0x70);
struct MountTask {
    ContentTask task;
    FilePath path;       // +0x38
    uint32_t container;  // +0x140
    int32_t kind;
};
static_assert(offsetof(MountTask, container) == 0x140 && sizeof(MountTask) == 0x148);
struct RemoveTask {
    ContentTask task;
    int32_t kind;        // +0x38
    FilePath path;       // +0x3c
    uint32_t container;  // +0x144
};
static_assert(offsetof(RemoveTask, container) == 0x144 && sizeof(RemoveTask) == 0x148);

struct InstallProgress {  // the console's installation, followed on a screen of its own
    const void* functions;
    const void* functions_2;
    int32_t handle;       // +0x10
    uint8_t listed;
    uint8_t pad_15[3];
    uint32_t chunks;      // +0x18
    uint8_t unknown_1c[0xc8];
    int32_t speed;        // +0xe4: the console's own, put back at the end
    int32_t seconds;      // +0xe8
    float done;           // +0xec
    uint64_t bytes;       // +0xf0
    uint8_t unknown_f8, failed, unknown_fa, unknown_fb;  // +0xf8
};
static_assert(offsetof(InstallProgress, speed) == 0xe4 && offsetof(InstallProgress, unknown_f8) == 0xf8);

D1_GAME_ABI void streaming_install_init(ContentManager* manager);                 // 000bac40
D1_GAME_ABI void streaming_install_shutdown();                                    // 000bacc0
D1_GAME_ABI void streaming_install_check(StreamingInstall* self, ContentStatus* status, const char* language);  // 000bad30
D1_GAME_ABI InstallProgress* install_progress_make(InstallProgress* self, uint64_t size, uint8_t unknown);      // 001e58e0
D1_GAME_ABI uint8_t marketplace_content_list(ContentManager* manager);            // 000bb950
D1_GAME_ABI uint8_t entitlements_list(ContentManager* manager);                   // 000bbc10
D1_GAME_ABI void content_unmount(ContentManager* manager, uint32_t container);    // 000bb060
D1_GAME_ABI void content_empty_when_idle(StreamingInstall* self);                 // 000bb170
D1_GAME_ABI uint8_t content_mount_run(MountTask* task);                           // 000bc4d0
D1_GAME_ABI uint8_t content_remove_run(RemoveTask* task);                         // 000bc640
D1_GAME_ABI uint8_t download_space(uint64_t* bytes);                              // 0008a470
D1_GAME_ABI uint8_t sku_is_trial();                                               // 00296990

inline ContentManager* content_manager() { return game_function<D1_GAME_ABI ContentManager*()>(0x000b89f0)(); }
// (null when the handle's element has no container)
inline ContentContainer* content_container(uint32_t handle) {
    return reinterpret_cast<ContentContainer*>(const_cast<uint8_t*>(tag_data(int32_t(handle))));
}
inline void container_state(ContentContainer* c, int32_t from, int32_t to) {
    game_function<D1_GAME_ABI void(ContentContainer*, int32_t, int32_t)>(0x000b8500)(c, from, to);
}

// Every container of a kind, as the engine walks a pool: 0008f550 finds the first, 000b98e0's loop (inlined) the next.
struct ContentWalk {
    int32_t at;
    uint32_t pad_04;
    const uint32_t* bits;
    int32_t count;
    uint32_t word;  // what is left of the bits' word
};
static_assert(sizeof(ContentWalk) == 0x18);
inline void content_walk_next(ContentWalk& w, const ContentPool& pool) {
    do {
        do {
            const int32_t from = w.at;
            if (++w.at >= w.count) return;
            w.word >>= 1;
            if (w.word == 0) {
                w.at = (from + 0x20) & ~0x1f;
                for (;; w.at += 0x20) {
                    if (w.at >= w.count) return;
                    if ((w.word = w.bits[w.at >> 5]) != 0) break;
                }
            }
        } while (!(w.word & 1));
    } while (!(pool.head->used->bits[w.at >> 5 & 0x7ff] >> (w.at & 0x1f) & 1));
}
inline uint32_t content_handle(const ContentPool& pool, int32_t at) {
    if (uint16_t(at) == 0xffff) return ~0u;
    uint32_t serial;
    std::memcpy(&serial, pool.elements + (uint64_t(uint16_t(at)) * pool.stride + pool.serial_at), 4);
    serial &= pool.serial_mask;
    const uint32_t index = uint32_t(at) & 0x1fff;
    if (pool.number & 0x40000000) return (serial & 7) << 27 | (pool.number & 0x3fff) << 13 | index | 0x80000000;
    return (serial & 0xff) << 23 | (pool.number & 0x3ff) << 13 | index;
}
inline bool containers_idle(const ContentManager* manager) {
    for (const ContentPool& pool : manager->pools) {
        const uint32_t* const bits = pool.head->used->bits;
        ContentWalk w;
        game_function<D1_GAME_ABI void(ContentWalk*, const uint32_t*, int32_t)>(0x0008f550)(
            &w, bits, game_function<D1_GAME_ABI int32_t(const ContentPool*)>(0x0006f140)(&pool));
        for (; w.at < w.count; content_walk_next(w, pool)) {
            ContentContainer* const c = content_container(content_handle(pool, w.at));
            if (game_function<D1_GAME_ABI int32_t(ContentContainer*)>(0x000b7c40)(c) != kContentIdle) return false;
        }
    }
    return true;
}

// content_empty_when_idle: once no container is in use they are all forgotten (but a patch's), the downloads are
// deleted once, and if the game asked for it their storage is erased (erase).
template <class Erase>
inline void content_empty(ContentManager* const manager, Erase erase) {
    if (!containers_idle(manager)) return;
    const auto forget = game_function<D1_GAME_ABI void(ContentPool*)>(0x0006e0d0);
    for (const int32_t kind : {kCacheContent, kCdnContent, kMarketplaceContent, kEntitlementContent}) forget(&manager->pools[kind]);
    FilePath downloads;
    game_function<D1_GAME_ABI void(FilePath*)>(0x00087ad0)(&downloads);
    game_function<D1_GAME_ABI void(ContentManager*, FilePath*)>(0x000ba150)(manager, &downloads);
    if (game_function<D1_GAME_ABI uint8_t(ContentManager*)>(0x000ba9c0)(manager)) {
        if (game_function<D1_GAME_ABI uint8_t(FilePath*)>(0x0008abb0)(&downloads))
            game_function<D1_GAME_ABI uint8_t(FilePath*)>(0x0008b480)(&downloads);
        manager->downloads_erased = 1;
    }
    if (game_function<D1_GAME_ABI uint8_t(ContentManager*, int32_t)>(0x000ba970)(manager, kCdnContent)) {
        game_function<D1_GAME_ABI void(ContentManager*, int32_t)>(0x000ba9b0)(manager, kCdnContent);
        erase();
    }
    game_function<D1_GAME_ABI void(ContentManager*, int32_t)>(0x000ba960)(manager, 1);
}

}  // namespace d1::engine::platform
