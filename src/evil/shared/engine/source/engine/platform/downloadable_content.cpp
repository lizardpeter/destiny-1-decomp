// The engine's installed content on the console: its add-ons (libSceAppContent) and its streaming install
// (libScePlayGo) (include/engine/platform/downloadable_content.h). Verified by
// tests/replay/verify_downloadable_content.py. The names are made up (records/names.tsv).
#include "engine/platform/downloadable_content.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
D1_GAME_ABI int32_t playgo_open(int32_t* handle) { return call<D1_GAME_ABI int32_t(int32_t*, const void*)>(0x012ab180)(handle, nullptr); }
D1_GAME_ABI void addon_unmount(const char* point) { call<D1_GAME_ABI int32_t(const char*)>(0x012ab1c0)(point); }  // sceAppContentAddcontUnmount

struct InstallLanguage {  // 019058d0: a package suffix and the console's number for the language
    const char* suffix;
    uint32_t console;
    uint32_t pad;
};

// A listing may start: none runs, or another kind's does.
bool may_list(ContentManager* manager, int32_t busy) {
    return busy == 3 || call<D1_GAME_ABI uint8_t(ContentManager*, int32_t)>(0x000ba930)(manager, 3);
}
template <class Task>
Task* task_make(uint64_t functions) {
    auto* const t = call<D1_GAME_ABI Task*(ContentManager*, uint64_t, uint64_t, uint64_t)>(0x000ba9f0)(content_manager(), 0, 0, sizeof(Task));
    if (t) {
        ContentTask& task = t->task;
        call<D1_GAME_ABI void(ContentTask*)>(0x000bdd20)(&task);
        task.error = 0;
        task.unknown_20 = 0, task.unknown_24 = 0xffff, task.unknown_26 = 0;
        task.unknown_28 = 0, task.unknown_2c = 0xffff, task.unknown_2e = 0;
        task.functions = &image_global<const uint8_t>(functions);
    }
    return t;
}
void task_start(ContentManager* manager, ContentTask* task) { call<D1_GAME_ABI void(ContentManager*, ContentTask*)>(0x000baa20)(manager, task); }
}  // namespace

D1_GAME_ABI void streaming_install_init(ContentManager* manager) {
    StreamingInstall& self = content_manager()->install;
    self.manager = manager;
    self.reset_asked = 0;
    manager->status.chunks_left = 0;
    self.buffer = nullptr, self.reserved = 0;
    self.buffer_size = 0x200000;
    self.buffer = call<D1_GAME_ABI void*(uint32_t, uint32_t, uint64_t, uint32_t, const char*, uint16_t*)>(0x000af600)(
        0xffff, 1, 0x200000, 3, &image_global<const char>(0x01613e2f), &self.arena);  // "PlayGo Buffer"
}
D1_FAITHFUL(000bac40, streaming_install_init);

D1_GAME_ABI void streaming_install_shutdown() {
    StreamingInstall& self = content_manager()->install;
    call<D1_GAME_ABI int32_t()>(0x012ab160)();  // scePlayGoTerminate
    call<D1_GAME_ABI void(uint32_t)>(0x000af8f0)(self.arena);
    self.arena = 0xffff;
}
D1_FAITHFUL(000bacc0, streaming_install_shutdown);

D1_GAME_ABI void streaming_install_check(StreamingInstall* self, ContentStatus* status, const char* language) {
    if (call<D1_GAME_ABI int32_t(const void*)>(0x012ab170)(&self->buffer) != 0) return;  // scePlayGoInitialize
    int32_t handle;
    if (playgo_open(&handle) != 0) return;
    const auto* const languages = &image_global<const InstallLanguage>(0x019058d0);
    uint32_t number = 1;  // (english, for one that isn't known)
    for (uint32_t i = 0; i < 12; ++i)
        if (call<D1_GAME_ABI int32_t(const char*, const char*)>(0x00064e90)(languages[i].suffix, language) == 0) {
            number = languages[i].console;
            break;
        }
    const uint64_t mask = number <= 0x3f ? 1ull << (0x3f - number) : 0;
    if (call<D1_GAME_ABI int32_t(int32_t, uint64_t)>(0x012ab190)(handle, mask) == 0) {  // scePlayGoSetLanguageMask
        uint32_t chunks[100], count = 0;
        if (call<D1_GAME_ABI int32_t(int32_t, uint32_t*, uint32_t, uint32_t*)>(0x012ab1a0)(handle, chunks, 100, &count) == 0)  // scePlayGoGetToDoList
            status->chunks_left = int32_t(count);
    }
    call<D1_GAME_ABI int32_t(int32_t)>(0x012ab1b0)(handle);  // scePlayGoClose
}
D1_FAITHFUL(000bad30, streaming_install_check);

D1_GAME_ABI InstallProgress* install_progress_make(InstallProgress* self, uint64_t, uint8_t unknown) {
    if (call<D1_GAME_ABI ContentStatus*()>(0x000ba160)()->chunks_left == 0 || !self) return nullptr;
    self->functions = &image_global<const uint8_t>(0x01907dc0);
    self->functions_2 = &image_global<const uint8_t>(0x01907e48);
    self->listed = 0;
    self->chunks = 0;
    self->speed = self->seconds = -1;
    self->done = 0;
    self->bytes = 0;
    self->unknown_f8 = self->failed = 1;
    self->unknown_fa = unknown;
    self->unknown_fb = 0;
    if (playgo_open(&self->handle) == 0 &&
        call<D1_GAME_ABI int32_t(int32_t, int32_t*)>(0x012ab490)(self->handle, &self->speed) == 0 &&  // scePlayGoGetInstallSpeed
        call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012ab4a0)(self->handle, 2) == 0) {              // scePlayGoSetInstallSpeed: full
        self->failed = 0;
        (*reinterpret_cast<D1_GAME_ABI void (*const*)(InstallProgress*)>(static_cast<const uint8_t*>(self->functions) + 0x48))(self);
    }
    return self;
}
D1_FAITHFUL(001e58e0, install_progress_make);

D1_GAME_ABI uint8_t marketplace_content_list(ContentManager* manager) {
    if (!may_list(manager, manager->busy)) return 0;
    if (!manager->listing[kMarketplaceContent]) {
        manager->listing[kMarketplaceContent] = 1;
        FilePath unused;
        call<D1_GAME_ABI void(FilePath*, int32_t)>(0x00087af0)(&unused, 0xc);
        auto* const t = task_make<ListMarketplaceTask>(0x01905760);
        t->key_kind = 0xb0000000;
        t->found = nullptr;
        t->done = 0;
        for (uint8_t& c : t->label) c = 0;
        t->at = t->count = 0;
        task_start(manager, &t->task);
    }
    return 1;
}
D1_FAITHFUL(000bb950, marketplace_content_list);

D1_GAME_ABI uint8_t entitlements_list(ContentManager* manager) {
    if (!may_list(manager, call<D1_GAME_ABI int32_t(ContentManager*)>(0x000b9100)(manager))) return 0;
    if (!manager->listing[kEntitlementContent]) {
        manager->listing[kEntitlementContent] = 1;
        auto* const t = task_make<ListEntitlementsTask>(0x019057c0);
        t->service_label = 0;
        t->count = t->at = 0;
        t->key = 0;
        t->found = nullptr;
        t->done = 0;
        task_start(manager, &t->task);
    }
    return 1;
}
D1_FAITHFUL(000bbc10, entitlements_list);

D1_GAME_ABI void content_unmount(ContentManager*, uint32_t container) {
    content_manager();
    ContentContainer* const c = content_container(container);
    if (!c) return;
    if (c->kind == kMarketplaceContent) addon_unmount(c->mount_point);
    container_state(c, kContentMounted, kContentIdle);
}
D1_FAITHFUL(000bb060, content_unmount);

D1_GAME_ABI void content_empty_when_idle(StreamingInstall* self) {
    content_empty(self->manager, [] {
        char point[0x10];
        call<D1_GAME_ABI char*(char*, const char*, int64_t)>(0x00065030)(point, &image_global<const char>(0x01610046), sizeof point);  // "/download0"
        call<D1_GAME_ABI int32_t(const char*)>(0x012ab1d0)(point);  // sceAppContentDownloadDataFormat
    });
}
D1_FAITHFUL(000bb170, content_empty_when_idle);

D1_GAME_ABI uint8_t content_mount_run(MountTask* task) {
    if (task->kind == kMarketplaceContent) {
        ContentContainer* const c = content_container(task->container);
        call<D1_GAME_ABI int32_t(uint32_t, const char*, char*)>(0x012ab1e0)(0, c->label, c->mount_point);  // sceAppContentAddcontMount
        return 1;
    }
    char path[0x100];
    call<D1_GAME_ABI char*(const FilePath*, char*, int32_t)>(0x000886e0)(&task->path, path, sizeof path);
    const int32_t folder = call<D1_GAME_ABI int32_t(const char*, int32_t, uint32_t)>(0x012aad70)(path, 0x20000, 0x16d);  // sceKernelOpen: a directory
    if (folder < 0) call<D1_GAME_ABI int32_t(const char*, uint32_t)>(0x012aada0)(path, 0x1ff);                           // sceKernelMkdir
    else call<D1_GAME_ABI int32_t(int32_t)>(0x012aad90)(folder);                                                        // sceKernelClose
    return 1;
}
D1_FAITHFUL(000bc4d0, content_mount_run);

D1_GAME_ABI uint8_t content_remove_run(RemoveTask* task) {
    ContentContainer* const c = task->container == ~0u ? nullptr : content_container(task->container);
    if (task->kind != kMarketplaceContent) {
        call<D1_GAME_ABI uint8_t(FilePath*)>(0x0008b480)(&task->path);
        return 1;
    }
    const int32_t state = call<D1_GAME_ABI int32_t(ContentContainer*)>(0x000b7c40)(c);
    if (state == kContentIdle) {
        container_state(c, kContentIdle, kContentRemoving);
    } else if (state == kContentMounted) {
        char point[0x10];
        std::memcpy(point, c->mount_point, sizeof point);
        addon_unmount(point);
        container_state(c, kContentMounted, kContentIdle);
    }
    return 1;
}
D1_FAITHFUL(000bc640, content_remove_run);

D1_GAME_ABI uint8_t download_space(uint64_t* bytes) {
    uint64_t kib = 0;
    const char* const point = &image_global<const char>(0x01ac6240);
    if (call<D1_GAME_ABI int32_t(const char*, uint64_t*)>(0x012aae40)(point, &kib) != 0) return 0;  // sceAppContentDownloadDataGetAvailableSpaceKb
    *bytes = kib << 10;
    return 1;
}
D1_FAITHFUL(0008a470, download_space);

D1_GAME_ABI uint8_t sku_is_trial() {
    int32_t sku = 0;  // 3: the full game
    call<D1_GAME_ABI int32_t(uint32_t, int32_t*)>(0x012ab770)(0, &sku);  // sceAppContentAppParamGetInt
    return sku != 3;
}
D1_FAITHFUL(00296990, sku_is_trial);

}  // namespace d1::engine::platform
