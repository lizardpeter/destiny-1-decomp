// Link the production FIOS import adapter and the exact callback entry against
// isolated host-side runtime/mapping doubles. No retail executable is loaded.
#include "fios_imports.h"
#include "file_device.h"
#include "fios_contract.h"
#include "fios_binary_contract.h"
#include "runtime.h"
#include "nid.h"
#include "guest_call4_asm.h"
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <string>

asm(R"(
    .data
    .balign 16
    .globl d1_root_frame
d1_root_frame:
    .quad d1_root_frame
    .quad 0
)");

namespace {
std::atomic<unsigned> callback_count{0}, tls_count{0};
std::atomic<uint32_t> expected_status{0};
static void check(bool ok) { if (!ok) { std::fputs("native FIOS import regression failed\n", stderr); std::abort(); } }
template<class Fn> Fn entry(const char* name) {
    auto p = d1::native_fios_import(d1::nid_of(name));
    check(p != nullptr);
    return reinterpret_cast<Fn>(p);
}
extern "C" D1_SYSV uint64_t terminal_callback(uint64_t context, uint64_t, uint64_t event, uint64_t status) {
    check(context == 0x12345678abcdef09ull && event == 1 && status == expected_status.load());
    ++callback_count;
    return 0;
}
}

namespace d1 {
Runtime& rt() { static Runtime r; return r; }
struct HostThread {};
HostThread* host_thread_self_named(const char*) { static HostThread t; return &t; }
void register_guest_thread(const char*) {}
void* tls_create_thread_block() { ++tls_count; return nullptr; }
void tls_set_current(void*) {}
void log(const char*, ...) {}
namespace os { void set_thread_name(const char*) {} }
}

int main(int argc, char** argv) {
    check(argc == 2);
    namespace fs = std::filesystem;
    using namespace d1::fios_contract;
    const fs::path root = argv[1];
    check(fs::create_directory(root) && fs::create_directory(root / "assets") && fs::create_directory(root / "data"));
    d1::rt().app0 = (root / "assets").string();
    d1::rt().data_root = (root / "data").string();
    d1::Module m;
    m.text_lo = reinterpret_cast<uint64_t>(&terminal_callback);
    m.text_hi = m.text_lo + 1;
    d1::rt().modules.push_back(m);
    d1::native_fios_prepare();
    // The FIOS imports still called: by the executable's middleware and by libc.prx.
    const std::pair<const char*, const char*> symbols[] = {
        {"sceFiosFHOpenSync","b44anV2D7K0"},{"sceFiosFHOpenWithModeSync","w13Ojm7ON9o"},
        {"sceFiosFHCloseSync","AOujSGqU+ms"},{"sceFiosFHReadSync","Bn2ZF4ZjeuQ"},
        {"sceFiosFHWriteSync","Kl-TbrDU9YM"},
        {"sceFiosFHTell","MrRFrdgpsx8"},{"sceFiosFHSeek","xReSebwKApA"},
        {"sceFiosFHSyncSync","EzzSJz6yuMc"},{"sceFiosIsValidHandle","8IGjwtnvYwI"},
        {"sceFiosStatSync","jayvY07C5dk"},{"sceFiosDHOpenSync","GGqucL9F+YI"},
        {"sceFiosDHReadSync","odjOGg8harg"},{"sceFiosDHCloseSync","0-p4O8FINmU"},
        {"sceFiosDirectoryCreate","-ULUBK21QgE"},{"sceFiosDeleteSync","KsVTc04kN9k"},
        {"sceFiosFileDeleteSync","bDupEgbQ6Fk"},{"sceFiosRenameSync","G-39lsdSgXo"}
    };
    static_assert(std::size(symbols) == 17);
    for (auto [name,nid] : symbols) check(d1::nid_of(name) == nid && d1::native_fios_import(nid));
    // The engine's own file layer calls the PC file device (P0077): its FIOS imports are gone.
    for (const char* gone : {"sceFiosInitialize", "sceFiosTerminate", "sceFiosFHPread", "sceFiosFHPwrite",
                             "sceFiosOpGetActualCount", "sceFiosOpDelete", "sceFiosFHGetSize",
                             "sceFiosDirectoryDeleteSync"})
        check(!d1::native_fios_import(d1::nid_of(gone)));
    check(!d1::native_fios_import("missing-nid"));
    auto open = entry<uint32_t(D1_SYSV *)(const OperationAttributes*, uint32_t*, const char*, const OpenAttributes*)>("sceFiosFHOpenSync");
    auto close = entry<uint32_t(D1_SYSV *)(const OperationAttributes*, uint32_t)>("sceFiosFHCloseSync");
    auto write = entry<int64_t(D1_SYSV *)(const OperationAttributes*, uint32_t, const void*, int64_t)>("sceFiosFHWriteSync");
    auto read = entry<int64_t(D1_SYSV *)(const OperationAttributes*, uint32_t, void*, int64_t)>("sceFiosFHReadSync");
    auto seek = entry<int64_t(D1_SYSV *)(uint32_t, int64_t, uint32_t)>("sceFiosFHSeek");
    auto mkdir = entry<uint32_t(D1_SYSV *)(const OperationAttributes*, const char*)>("sceFiosDirectoryCreate");
    auto erase_file = entry<uint32_t(D1_SYSV *)(const OperationAttributes*, const char*)>("sceFiosFileDeleteSync");
    auto erase = entry<uint32_t(D1_SYSV *)(const OperationAttributes*, const char*)>("sceFiosDeleteSync");
    OpenAttributes options{};
    options.flags = 3 | 8 | 16;
    uint32_t file = 0;
    check(open(nullptr, &file, "/data/file", &options) == 0 && file);
    check(write(nullptr, file, "hello", 5) == 5);
    char back[8]{};
    check(seek(file, 0, 0) == 0 && read(nullptr, file, back, 8) == 5 && std::string(back) == "hello");
    // An asynchronous call's completion runs the guest callback on the device's callback thread.
    OperationAttributes attr{};
    attr.callback = reinterpret_cast<uint64_t>(&terminal_callback);
    attr.user_context = 0x12345678abcdef09ull;
    expected_status = 0;
    check(mkdir(&attr, "/data/dir") != 0);
    d1::file_device::drain();
    check(callback_count == 1 && tls_count == 1 && fs::is_directory(root / "data" / "data" / "dir"));
    check(close(nullptr, file) == 0 && erase_file(nullptr, "/data/file") == 0 && erase(nullptr, "/data/dir") == 0);
    check(fs::remove(root / "assets") && fs::remove(root / "data" / "data") && fs::remove(root / "data") && fs::remove(root));
    std::puts("17 FIOS NIDs (8 retired gone), real import adapter, sync IO, four-argument ABI callback on the device thread passed");
}
