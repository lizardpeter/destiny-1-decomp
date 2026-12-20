// Transitional retail import boundary. All operations use one native provider;
// never mix its file, directory or operation handles with the retail PRX.
#include "host_sync.h"
#include "fios_imports.h"
#include "fios_contract.h"
#include "fios_native_core.h"
#include "file_device.h"
#include "hle.h"
#include "host_memory.h"
#include "nid.h"
#include "runtime.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace d1 {
void register_guest_thread(const char* name);

namespace {
using namespace fios_contract;
using fios_native::Core;
using pc_io::Queue;
using pc_io::Result;
using pc_io::error;

// The original game exits through the runtime's process exit path. Keep this
// provider alive for late libc calls, rather than racing static destruction
// against guest threads. Termination drains outstanding I/O and callbacks.
Core* core = nullptr;
thread_local bool in_callback = false;
constexpr uint32_t kUnsupported = 0x80820006;
constexpr uint32_t kInvalid = 0x80820008;
constexpr uint32_t kFailure = 0x80820001;

template<class R, class F> R boundary(R failure, F&& fn) noexcept {
    if (!core) return failure;
    try { return fn(); }
    catch (const std::exception& e) { log("native FIOS: %s", e.what()); }
    catch (...) { log("native FIOS: unexpected host exception"); }
    return failure;
}
bool supported_attributes(const OperationAttributes* a, bool allow_callback) {
    if (!a) return true;
    if (a->unknown00 || (!allow_callback && (a->callback || a->user_context))) return false;
    for (auto v : a->unknown18) if (v) return false;
    return true;
}
bool executable_callback(uint64_t addr) {
    for (const auto& m : rt().modules)
        if (addr >= m.text_lo && addr < m.text_hi) return true;
    return false;
}
bool callback_for(const OperationAttributes* attr, uint64_t requested, bool is_read, Queue::Callback& out) {
    if (!supported_attributes(attr, true)) {
        log("native FIOS: unverified operation attributes");
        return false;
    }
    if (!attr || !attr->callback) return true;
    const auto callback = attr->callback;
    const auto context = attr->user_context;
    if (!executable_callback(callback)) {
        log("native FIOS: callback is outside a loaded executable segment");
        return false;
    }
    // Copy stack-owned attributes before returning to the original caller.
    out = [callback, context, requested, is_read](Queue::Id op, Result r) {
        file_device::enter_engine_thread("FileDeviceCallback");
        uint32_t result = fios_native::status(r.error);
        // 0x5690 treats EOF as a successful short synchronous count; the
        // engine's asynchronous caller recognizes the same status.
        if (!result && is_read && r.bytes < requested) result = kObservedReadStatus;
        in_callback = true;
        d1_call_guest4(reinterpret_cast<const void*>(callback), context, op, kTerminalCallbackEvent, result);
        in_callback = false;
    };
    return true;
}

uint32_t open_mode(const OperationAttributes* attr, uint32_t* out, const char* name,
                   const OpenAttributes* options, int32_t mode) {
    if (!out) return kInvalid;
    *out = 0;
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] {
        return core->open(name, options ? options->flags : uint16_t(1), mode, *out);
    });
}
uint32_t open(const OperationAttributes* attr, uint32_t* out, const char* name, const OpenAttributes* options) {
    return open_mode(attr, out, name, options, -1);
}
uint32_t close(const OperationAttributes* attr, uint32_t handle) {
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->close(handle); });
}
int64_t read_sync(const OperationAttributes* attr, uint32_t handle, void* data, int64_t count) {
    if (!supported_attributes(attr, false)) return int32_t(kUnsupported);
    if (count < 0 || (count && !data)) return int32_t(kInvalid);
    return boundary<int64_t>(int32_t(kFailure), [&] { return core->read(handle, data, uint64_t(count)); });
}
int64_t write_sync(const OperationAttributes* attr, uint32_t handle, const void* data, int64_t count) {
    if (!supported_attributes(attr, false)) return int32_t(kUnsupported);
    if (count < 0 || (count && !data)) return int32_t(kInvalid);
    return boundary<int64_t>(int32_t(kFailure), [&] { return core->write(handle, data, uint64_t(count)); });
}
int64_t tell(uint32_t handle) { return boundary<int64_t>(-1, [&] { return core->tell(handle); }); }
int64_t seek(uint32_t handle, int64_t offset, uint32_t origin) {
    return boundary<int64_t>(-1, [&] { return core->seek(handle, offset, origin); });
}
uint32_t sync(const OperationAttributes* attr, uint32_t handle) {
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->sync(handle); });
}
bool valid(uint32_t handle) { return boundary<bool>(false, [&] { return core->valid(handle); }); }
uint32_t stat(const OperationAttributes* attr, const char* name, Stat* out) {
    if (!out) return kInvalid;
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->stat(name, *out); });
}
uint32_t directory_open(const OperationAttributes* attr, uint32_t* out, const char* name,
                        uint64_t filter, uint64_t filter_context) {
    if (!out) return kInvalid;
    *out = 0;
    if (!supported_attributes(attr, false) || filter || filter_context) {
        log("native FIOS: directory filter/attribute contract not verified");
        return kUnsupported;
    }
    return boundary<uint32_t>(kFailure, [&] { return core->open_directory(name, *out); });
}
uint32_t directory_read(const OperationAttributes* attr, uint32_t handle, DirectoryEntry* out) {
    if (!out) return kInvalid;
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->read_directory(handle, *out); });
}
uint32_t directory_close(const OperationAttributes* attr, uint32_t handle) {
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->close_directory(handle); });
}
uint32_t directory_create(const OperationAttributes* attr, const char* name) {
    return boundary<uint32_t>(0, [&] {
        Queue::Callback callback;
        if (!callback_for(attr, 0, false, callback)) return uint32_t(0);
        std::error_code ec;
        return core->create_directory(name, std::move(callback), ec);
    });
}
template<Core::DeleteKind kind> uint32_t remove(const OperationAttributes* attr, const char* name) {
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->remove(name, kind); });
}
uint32_t rename(const OperationAttributes* attr, const char* from, const char* to) {
    if (!supported_attributes(attr, false)) return kUnsupported;
    return boundary<uint32_t>(kFailure, [&] { return core->rename(from, to); });
}
} // namespace

void native_fios_prepare() {
    if (core) return;
    file_device::prepare(rt().app0, rt().data_root);
    core = new Core(file_device::service());
}
void* native_fios_import(const std::string& nid) {
    // The FIOS imports still called: by the executable's middleware (00c375d0..00c3ebc0) and by libc.prx
    // (17 distinct NIDs). The engine's own file layer is on the PC file device (P0077).
    static const std::unordered_map<std::string, void*> table{
        {nid_of("sceFiosFHOpenSync"), guest_entry<&open>()},
        {nid_of("sceFiosFHOpenWithModeSync"), guest_entry<&open_mode>()},
        {nid_of("sceFiosFHCloseSync"), guest_entry<&close>()},
        {nid_of("sceFiosFHReadSync"), guest_entry<&read_sync>()},
        {nid_of("sceFiosFHWriteSync"), guest_entry<&write_sync>()},
        {nid_of("sceFiosFHTell"), guest_entry<&tell>()},
        {nid_of("sceFiosFHSeek"), guest_entry<&seek>()},
        {nid_of("sceFiosFHSyncSync"), guest_entry<&sync>()},
        {nid_of("sceFiosIsValidHandle"), guest_entry<&valid>()},
        {nid_of("sceFiosStatSync"), guest_entry<&stat>()},
        {nid_of("sceFiosDHOpenSync"), guest_entry<&directory_open>()},
        {nid_of("sceFiosDHReadSync"), guest_entry<&directory_read>()},
        {nid_of("sceFiosDHCloseSync"), guest_entry<&directory_close>()},
        {nid_of("sceFiosDirectoryCreate"), guest_entry<&directory_create>()},
        {nid_of("sceFiosDeleteSync"), guest_entry<&remove<Core::DeleteKind::any>>()},
        {nid_of("sceFiosFileDeleteSync"), guest_entry<&remove<Core::DeleteKind::file>>()},
        {nid_of("sceFiosRenameSync"), guest_entry<&rename>()}
    };
    const auto it = table.find(nid);
    return it == table.end() ? nullptr : it->second;
}
} // namespace d1
