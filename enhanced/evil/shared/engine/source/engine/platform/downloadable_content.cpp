// P0104: the PC's installed content is the game folder: all of the game, and not the trial. No streaming install is
// followed and no console store is asked for add-ons; the containers that are left are the game's own downloads, folders
// in the data folder. What the server grants the player (0059f520) isn't changed.
#include "engine/platform/downloadable_content.h"

#include "file_device.h"

namespace d1::engine::platform {

// (the 2 MB were the streaming install's working memory)
D1_GAME_ABI void streaming_install_init_enhanced(ContentManager* manager) {
    StreamingInstall& self = content_manager()->install;
    self = {};
    self.manager = manager;
    self.arena = 0xffff;
    manager->status.chunks_left = 0;
}
D1_ENHANCED(000bac40, streaming_install_init_enhanced);

D1_GAME_ABI void streaming_install_shutdown_enhanced() {}
D1_ENHANCED(000bacc0, streaming_install_shutdown_enhanced);

D1_GAME_ABI void streaming_install_check_enhanced(StreamingInstall*, ContentStatus* status, const char*) { status->chunks_left = 0; }
D1_ENHANCED(000bad30, streaming_install_check_enhanced);

D1_GAME_ABI InstallProgress* install_progress_make_enhanced(InstallProgress*, uint64_t, uint8_t) { return nullptr; }
D1_ENHANCED(001e58e0, install_progress_make_enhanced);

// There are no add-ons of a store's: a listing is done as soon as it may start, and finds none.
D1_GAME_ABI uint8_t marketplace_content_list_enhanced(ContentManager* manager) { return manager->busy == 0 || manager->busy == 3; }
D1_ENHANCED(000bb950, marketplace_content_list_enhanced);

D1_GAME_ABI uint8_t entitlements_list_enhanced(ContentManager* manager) { return manager->busy == 0 || manager->busy == 3; }
D1_ENHANCED(000bbc10, entitlements_list_enhanced);

D1_GAME_ABI void content_unmount_enhanced(ContentManager*, uint32_t container) {
    if (ContentContainer* const c = content_container(container)) container_state(c, kContentMounted, kContentIdle);
}
D1_ENHANCED(000bb060, content_unmount_enhanced);

D1_GAME_ABI void content_empty_when_idle_enhanced(StreamingInstall* self) {
    content_empty(self->manager, [] { file_device::make_directory(&image_global<const char>(0x01610046), true); });  // "/download0"
}
D1_ENHANCED(000bb170, content_empty_when_idle_enhanced);

D1_GAME_ABI uint8_t content_mount_run_enhanced(MountTask* task) {
    if (task->kind == kMarketplaceContent) return 1;  // (one the server's list names: nothing to mount)
    char path[0x100];
    game_function<D1_GAME_ABI char*(const FilePath*, char*, int32_t)>(0x000886e0)(&task->path, path, sizeof path);
    file_device::make_directory(path, false);
    return 1;
}
D1_ENHANCED(000bc4d0, content_mount_run_enhanced);

D1_GAME_ABI uint8_t content_remove_run_enhanced(RemoveTask* task) {
    if (task->kind != kMarketplaceContent) {
        game_function<D1_GAME_ABI uint8_t(FilePath*)>(0x0008b480)(&task->path);
        return 1;
    }
    ContentContainer* const c = task->container == ~0u ? nullptr : content_container(task->container);
    const int32_t state = game_function<D1_GAME_ABI int32_t(ContentContainer*)>(0x000b7c40)(c);
    if (state == kContentIdle) container_state(c, kContentIdle, kContentRemoving);
    else if (state == kContentMounted) container_state(c, kContentMounted, kContentIdle);
    return 1;
}
D1_ENHANCED(000bc640, content_remove_run_enhanced);

D1_GAME_ABI uint8_t download_space_enhanced(uint64_t* bytes) {
    *bytes = file_device::free_kib() << 10;
    return 1;
}
D1_ENHANCED(0008a470, download_space_enhanced);

D1_GAME_ABI uint8_t sku_is_trial_enhanced() { return 0; }
D1_ENHANCED(00296990, sku_is_trial_enhanced);

}  // namespace d1::engine::platform
