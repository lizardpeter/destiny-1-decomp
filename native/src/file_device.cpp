// The PC file device (file_device.h).
#include "file_device.h"

#include "host_sync.h"
#include "pc_errno.h"
#include "os.h"
#include "runtime.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace d1 {
void register_guest_thread(const char* name);
}

namespace d1::file_device {
namespace {
std::unique_ptr<pc_io::Service> g_service;
std::filesystem::path g_data;
thread_local bool g_engine_thread = false;
}  // namespace

void prepare(const std::filesystem::path& assets, const std::filesystem::path& data) {
    g_data = data;
    if (!g_service) g_service = std::make_unique<pc_io::Service>(assets, data, 2, 1024, 256ull << 20);
}
pc_io::Service& service() { return *g_service; }

std::optional<pc_io::RetailPath> resolve(const char* name, bool writing, std::error_code& ec) {
    auto p = pc_io::decode_retail_path(name, ec);
    if (!p) return {};
    if (service().paths().resolve(p->root, p->relative, writing, ec).empty() || ec) return {};
    if (writing && !p->mount.empty()) {
        service().paths().create_directory(p->mount, ec);
        if (ec) return {};
    }
    return p;
}

uint32_t open(const char* name, pc_io::OpenOptions options, std::error_code& ec) {
    const bool writing = options.access != pc_io::Access::read || options.create || options.truncate || options.append;
    auto p = resolve(name, writing, ec);
    if (!p) return 0;
    return service().open(p->root, p->relative, options, ec);
}
bool close(uint32_t file) { return service().close(file); }
int64_t size(uint32_t file, std::error_code& ec) {
    ec.clear();
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return -1; }
    const auto r = f->size();
    if (r.error) { ec = r.error; return -1; }
    return int64_t(r.bytes);
}
std::error_code remove(const char* name, bool directory_only) {
    std::error_code ec;
    auto p = resolve(name, true, ec);
    if (!p) return ec;
    bool directory = directory_only;
    if (!directory) {
        auto info = service().paths().stat(p->root, p->relative, ec);
        if (!info) return ec ? ec : pc_io::error(std::errc::no_such_file_or_directory);
        directory = info->type == std::filesystem::file_type::directory;
    }
    const bool ok = directory ? service().paths().remove_directory(p->relative, ec)
                              : service().paths().remove_file(p->relative, ec);
    if (!ok && !ec) ec = pc_io::error(std::errc::no_such_file_or_directory);
    return ec;
}
uint64_t write(uint32_t file, const void* data, uint64_t count, std::error_code& ec) {
    ec.clear();
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return 0; }
    const auto r = f->write(data, count);
    ec = r.error;
    return r.bytes;
}
uint64_t read(uint32_t file, void* dst, uint64_t count, std::error_code& ec) {
    ec.clear();
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return 0; }
    const auto r = f->read(dst, count);
    ec = r.error;
    return r.bytes;
}
int64_t seek(uint32_t file, int64_t offset, int origin, std::error_code& ec) {
    ec.clear();
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return -1; }
    if (origin < 0 || origin > 2) { ec = pc_io::error(std::errc::invalid_argument); return -1; }
    const auto r = f->seek(offset, origin == 0 ? pc_io::File::Origin::begin
                                   : origin == 1 ? pc_io::File::Origin::current
                                                 : pc_io::File::Origin::end);
    if (r.error) { ec = r.error; return -1; }
    return int64_t(r.bytes);
}
std::error_code sync(uint32_t file) {
    auto f = service().file(file);
    return f ? f->sync() : pc_io::error(std::errc::bad_file_descriptor);
}
std::error_code resize(uint32_t file, uint64_t bytes) {
    auto f = service().file(file);
    return f ? f->resize(bytes) : pc_io::error(std::errc::bad_file_descriptor);
}
uint64_t read_from(uint32_t file, uint64_t offset, void* dst, uint64_t count, std::error_code& ec) {
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return 0; }
    const auto r = f->read_at(offset, dst, count);
    ec = r.error;
    return r.bytes;
}
uint64_t write_to(uint32_t file, uint64_t offset, const void* src, uint64_t count, std::error_code& ec) {
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return 0; }
    const auto r = f->write_at(offset, src, count);
    ec = r.error;
    return r.bytes;
}
namespace {
constexpr auto kWritable = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;
}
std::optional<Stat> stat(const char* name, std::error_code& ec) {
    auto p = resolve(name, false, ec);
    if (!p) return {};
    auto info = service().paths().stat(p->root, p->relative, ec);
    if (!info) { if (!ec) ec = pc_io::error(std::errc::no_such_file_or_directory); return {}; }
    Stat s;
    s.size = info->size;
    s.directory = info->type == std::filesystem::file_type::directory;
    s.read_only = p->root == pc_io::Root::assets || (info->permissions & kWritable) == std::filesystem::perms::none;
    const auto t = std::chrono::file_clock::to_sys(info->modified);
    s.modified_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
    return s;
}
std::optional<Stat> stat_file(uint32_t file, std::error_code& ec) {
    auto f = service().file(file);
    if (!f) { ec = pc_io::error(std::errc::bad_file_descriptor); return {}; }
    const auto r = f->status();
    ec = r.error;
    if (ec) return {};
    return Stat{r.size, r.modified * 1000000000, false, r.read_only};
}
std::error_code unlink(const char* name) {
    std::error_code ec;
    auto p = resolve(name, true, ec);
    if (!p) return ec;
    if (!service().paths().remove_file(p->relative, ec) && !ec) ec = pc_io::error(std::errc::no_such_file_or_directory);
    return ec;
}
std::error_code truncate(const char* name) {
    std::error_code ec;
    auto p = resolve(name, true, ec);
    if (!p) return ec;
    const auto full = service().paths().resolve(p->root, p->relative, true, ec);
    if (ec) return ec;
    patiently(ec, [&](std::error_code& why) { return std::filesystem::resize_file(full, 0, why), 0; });
    return ec;
}
std::error_code rename(const char* from, const char* to) {
    std::error_code ec;
    auto a = resolve(from, true, ec);
    if (!a) return ec;
    auto b = resolve(to, true, ec);
    if (!b) return ec;
    const auto src = service().paths().resolve(a->root, a->relative, true, ec);
    if (ec) return ec;
    const auto dst = service().paths().resolve(b->root, b->relative, true, ec);
    if (ec) return ec;
    patiently(ec, [&](std::error_code& why) { return std::filesystem::rename(src, dst, why), 0; });
    return ec;
}
namespace {
// The host's path of a name whose file is to be changed.
std::filesystem::path changeable(const char* name, std::error_code& ec) {
    auto p = resolve(name, true, ec);
    return p ? service().paths().resolve(p->root, p->relative, true, ec) : std::filesystem::path();
}
}  // namespace
std::error_code set_read_only(const char* name, bool read_only) {
    std::error_code ec;
    const auto full = changeable(name, ec);
    if (!ec)
        std::filesystem::permissions(full, read_only ? kWritable : std::filesystem::perms::owner_write,
                                     read_only ? std::filesystem::perm_options::remove : std::filesystem::perm_options::add, ec);
    return ec;
}
std::error_code set_modified(const char* name, int64_t seconds) {
    std::error_code ec;
    const auto full = changeable(name, ec);
    const auto at = std::chrono::sys_time<std::chrono::seconds>(std::chrono::seconds(seconds));
    if (!ec) std::filesystem::last_write_time(full, std::chrono::file_clock::from_sys(at), ec);
    return ec;
}
std::error_code mkdir(const char* name) {
    std::error_code ec;
    auto p = resolve(name, true, ec);
    if (!p) return ec;
    if (!service().paths().create_directory(p->relative, ec) && !ec) ec = pc_io::error(std::errc::file_exists);
    return ec;
}
std::error_code rmdir(const char* name) { return remove(name, true); }

namespace {
struct Listing {
    std::filesystem::directory_iterator it;
    bool started = false;
};
std::mutex g_listings_lock;
std::unordered_map<uint32_t, Listing> g_listings;
uint32_t g_next_listing = 0;
}  // namespace

uint32_t open_directory(const char* name, std::error_code& ec) {
    auto p = resolve(name, false, ec);
    if (!p) return 0;
    const auto full = service().paths().resolve(p->root, p->relative, false, ec);
    if (ec) return 0;
    std::filesystem::directory_iterator it(full, ec);
    if (ec) return 0;
    std::lock_guard lock(g_listings_lock);
    const uint32_t id = ++g_next_listing;
    g_listings.emplace(id, Listing{std::move(it)});
    return id;
}
bool next_entry(uint32_t directory, Entry& e) {
    std::lock_guard lock(g_listings_lock);
    auto l = g_listings.find(directory);
    if (l == g_listings.end()) return false;
    auto& it = l->second.it;
    std::error_code ec;
    if (l->second.started && it != std::filesystem::directory_iterator()) it.increment(ec);
    l->second.started = true;
    if (ec || it == std::filesystem::directory_iterator()) return false;
    e.name = it->path().filename().string();
    const auto type = it->symlink_status(ec).type();
    e.kind = type == std::filesystem::file_type::regular     ? Entry::Kind::file
             : type == std::filesystem::file_type::directory ? Entry::Kind::directory
                                                             : Entry::Kind::other;
    return true;
}
bool close_directory(uint32_t directory) {
    std::lock_guard lock(g_listings_lock);
    return g_listings.erase(directory) != 0;
}

int32_t game_errno(const std::error_code& ec) { return pc_io::freebsd_errno(ec); }

uint32_t read_at(uint32_t file, uint64_t offset, void* dst, uint64_t count, pc_io::Queue::Callback done,
                 std::error_code& ec) {
    return service().read_at(file, offset, dst, count, std::move(done), ec);
}
uint32_t write_at(uint32_t file, uint64_t offset, const void* src, uint64_t count, pc_io::Queue::Callback done,
                  std::error_code& ec) {
    return service().write_at(file, offset, src, count, std::move(done), ec);
}
uint64_t operation_bytes(uint32_t operation) {
    pc_io::Result r;
    return service().poll(operation, r) ? r.bytes : 0;
}
bool retire(uint32_t operation) { return service().delete_operation(operation); }
void drain() { service().drain(); }
std::error_code make_directory(const char* name, bool empty) {
    std::error_code ec;
    auto p = resolve(name, true, ec);
    if (!p) return ec;
    const auto full = service().paths().resolve(p->root, p->relative, true, ec);
    if (ec) return ec;
    if (empty) {
        patiently(ec, [&](std::error_code& why) { return std::filesystem::remove_all(full, why); });
        if (ec) return ec;
    }
    std::filesystem::create_directories(full, ec);
    return ec;
}
uint64_t free_kib() {
    std::error_code ec;
    const auto s = std::filesystem::space(g_data, ec);
    return ec ? 0 : uint64_t(s.available) / 1024;
}

void enter_engine_thread(const char* name) {
    if (g_engine_thread) return;
    tls_set_current(tls_create_thread_block());
    host_thread_self_named(name);
    register_guest_thread(name);
    os::set_thread_name(name);
    g_engine_thread = true;
}

}  // namespace d1::file_device
