// The engine's web requests (include/engine/platform/web_worker.h). Verified by tests/replay/verify_http_wrapper.py. Names:
// records/names.tsv.
#include "engine/platform/web_worker.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
}  // namespace

// Of the servers' certificates only the game's own is trusted, and its own function (0009ec10) judges what is wrong with one.
D1_GAME_ABI void web_worker_create(WebWorker* w, uint8_t alone) {
    web_worker_make(w, alone, [&] {
        struct Text {
            const char* at;
            uint64_t size;
        };
        const char* const certificate = call<D1_GAME_ABI const char*()>(0x0009d640)();
        const Text text = {certificate, call<D1_GAME_ABI uint64_t(const char*)>(0x000652b0)(certificate)};
        const Text* const list = &text;
        call<D1_GAME_ABI void(WebWorker*)>(0x0122ce20)(w);  // again: it was done by the class it is derived from
        const int32_t library = int32_t(call<D1_GAME_ABI int64_t(demonware::ConsoleHttp*)>(0x01231000)(w->http.console));
        call<D1_GAME_ABI int32_t(int32_t, int32_t, const Text* const*, const void*, const void*)>(0x012aafa0)(library, 1, &list, nullptr, nullptr);  // sceHttpsLoadCert
        call<D1_GAME_ABI int32_t(int32_t, const void*, void*)>(0x012aafb0)(w->http.settings, &image_global<const uint8_t>(0x0009ec10), nullptr);  // sceHttpsSetSslCallback
    });
}
D1_FAITHFUL(0009ea30, web_worker_create);

}  // namespace d1::engine::platform
