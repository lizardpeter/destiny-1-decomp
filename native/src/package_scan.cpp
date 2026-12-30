// Reading the game's packages directly (not through the game's loader): every shader in the game,
// for the first-launch shader compile. Tiger package v24 layout: docs/tiger-package-format.md.
// Blocks are decompressed with the game's own Oodle LZ decoder, called in place.
#include "package_scan.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "d1/image.h"
#include "port.h"
#include "runtime.h"
#include <chrono>

namespace fs = std::filesystem;

namespace d1::pkg {
namespace {

// The game's Oodle LZ decoder (statically linked in the executable; no thread-local state).
// 0126c8c0 OodleLZDecoder_Create(compressor, raw length, memory or null)
// 0126ca00 OodleLZDecoder_DecodeSome(decoder, buffer, position, buffer size, buffer free, compressed,
//          compressed available, fuzz safe, check crc, out: {decoded, compressed used, ...})
using DecoderCreate = D1_GAME_ABI void*(int compressor, int64_t raw_len, void* memory);
using DecoderDecodeSome = D1_GAME_ABI int(void* decoder, void* buf, int64_t pos, int64_t size, int64_t avail,
                                          const void* comp, int64_t comp_avail, int fuzz_safe, int check_crc,
                                          int32_t* out);
constexpr uint64_t kDecoderCreate = 0x0126c8c0, kDecoderDecodeSome = 0x0126ca00;
constexpr uint32_t kBlockSize = 0x40000;

uint64_t image_base() { return rt().modules.empty() ? kImageBase : rt().modules[0].base; }

// One compressed block into out (kBlockSize bytes, or fewer for a package's last block).
bool decompress(const uint8_t* comp, size_t comp_len, std::vector<uint8_t>& out) {
    static thread_local std::unique_ptr<uint8_t[]> mem(new uint8_t[1 << 20]);
    auto* create = reinterpret_cast<DecoderCreate*>(image_base() + kDecoderCreate);
    auto* some = reinterpret_cast<DecoderDecodeSome*>(image_base() + kDecoderDecodeSome);
    out.assign(kBlockSize, 0);
    void* dec = create(0, kBlockSize, mem.get());
    if (!dec) return false;
    int64_t pos = 0, used = 0;
    for (int guard = 0; guard < 4096 && pos < kBlockSize && used < int64_t(comp_len); ++guard) {
        int32_t o[8] = {};
        if (!some(dec, out.data(), pos, kBlockSize, kBlockSize - pos, comp + used, int64_t(comp_len) - used, 0, 0, o))
            return false;
        if (o[0] == 0 && o[1] == 0) break;
        pos += o[0], used += o[1];
    }
    out.resize(size_t(pos));
    return pos > 0;
}

struct Entry {
    uint32_t reference, info;
    uint64_t block_info;
    uint32_t type() const { return info & 0xFF; }
    uint32_t subtype() const { return info >> 24; }
    uint32_t block() const { return uint32_t(block_info & 0x3FFF); }
    uint32_t offset() const { return uint32_t((block_info >> 14) & 0x3FFF) << 4; }
    uint32_t size() const { return uint32_t((block_info >> 28) & 0x3FFFFFFF); }
};
struct Block {
    uint32_t offset, size;
    uint16_t patch, flags;
    uint8_t sha1[20];
};
static_assert(sizeof(Entry) == 16 && sizeof(Block) == 32);

struct Package {
    std::string base;                    // directory + name without "_<patch>.pkg"
    uint16_t id = 0;
    std::vector<Entry> entries;
    std::vector<Block> blocks;
    std::map<uint32_t, std::vector<uint8_t>> cache;  // decompressed blocks
    std::map<uint16_t, FILE*> files;
    ~Package() {
        for (auto& [p, f] : files) if (f) std::fclose(f);
    }
    FILE* file(uint16_t patch) {
        auto& f = files[patch];
        if (!f) f = std::fopen((base + "_" + std::to_string(patch) + ".pkg").c_str(), "rb");
        return f;
    }
    const std::vector<uint8_t>* block(uint32_t i) {
        if (i >= blocks.size()) return nullptr;
        auto it = cache.find(i);
        if (it != cache.end()) return &it->second;
        const Block& b = blocks[i];
        if (b.flags & ~1u) return nullptr;  // encrypted or unavailable (not seen in D1 PS4 packages)
        FILE* f = file(b.patch);
        if (!f) return nullptr;
        std::vector<uint8_t> raw(b.size);
        std::fseek(f, long(b.offset), SEEK_SET);
        if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) return nullptr;
        std::vector<uint8_t> out;
        if (b.flags & 1) {
            if (!decompress(raw.data(), raw.size(), out)) return nullptr;
        } else out = std::move(raw);
        if (cache.size() > 64) cache.erase(cache.begin());
        return &(cache[i] = std::move(out));
    }
    bool read(const Entry& e, std::vector<uint8_t>& out) {
        out.clear();
        out.reserve(e.size());
        uint32_t bi = e.block(), off = e.offset();
        while (out.size() < e.size()) {
            const auto* b = block(bi);
            if (!b || off > b->size()) return false;
            const size_t n = std::min<size_t>(e.size() - out.size(), b->size() - off);
            out.insert(out.end(), b->begin() + off, b->begin() + off + n);
            ++bi, off = 0;
            if (!n) return false;
        }
        return true;
    }
};

bool open_package(const std::string& base, uint16_t patch, Package& p) {
    FILE* f = std::fopen((base + "_" + std::to_string(patch) + ".pkg").c_str(), "rb");
    if (!f) return false;
    uint8_t h[0x140];
    bool ok = std::fread(h, 1, sizeof h, f) == sizeof h;
    uint32_t ne = 0, eo = 0, nb = 0, bo = 0;
    if (ok) {
        std::memcpy(&p.id, h + 4, 2);
        std::memcpy(&ne, h + 0xB4, 4), std::memcpy(&eo, h + 0xB8, 4);
        std::memcpy(&nb, h + 0xD0, 4), std::memcpy(&bo, h + 0xD4, 4);
        uint16_t version;
        std::memcpy(&version, h, 2);
        ok = version == 24 && ne < (1u << 20) && nb < (1u << 20);
    }
    if (ok) {
        p.entries.resize(ne), p.blocks.resize(nb);
        std::fseek(f, long(eo), SEEK_SET);
        ok = std::fread(p.entries.data(), sizeof(Entry), ne, f) == ne;
        std::fseek(f, long(bo), SEEK_SET);
        ok = ok && std::fread(p.blocks.data(), sizeof(Block), nb, f) == nb;
    }
    std::fclose(f);
    p.base = base;
    return ok;
}

}  // namespace

std::vector<std::string> package_names(const std::string& app0) {
    // the newest patch of each package (the one whose tables describe it; older patches hold blocks)
    std::map<std::string, int> newest;
    for (const char* sub : {"packages", "pkgcache"}) {
        std::error_code ec;
        for (const auto& de : fs::directory_iterator(fs::path(app0) / sub, ec)) {
            const std::string n = de.path().filename().string();
            if (n.size() < 6 || n.compare(n.size() - 4, 4, ".pkg")) continue;
            const size_t us = n.rfind('_');
            if (us == std::string::npos) continue;
            if (std::string(sub) == "pkgcache" && fs::exists(fs::path(app0) / "packages" / n, ec)) continue;
            const std::string base = (de.path().parent_path() / n.substr(0, us)).string();
            const int patch = std::atoi(n.c_str() + us + 1);
            auto it = newest.find(base);
            if (it == newest.end() || it->second < patch) newest[base] = patch;
        }
    }
    std::vector<std::string> out;
    for (const auto& [b, p] : newest) out.push_back(b + "_" + std::to_string(p));
    return out;
}

Scan scan_shaders(const std::string& app0, const std::function<void(const ShaderEntry&)>& each,
                  const std::function<bool(uint32_t kind)>& wanted, std::atomic<size_t>* share) {
    Scan s;
    const std::vector<std::string> names = package_names(app0);
    std::atomic<size_t> own{0};
    // the packages other packages' headers name, by id (a few kept open)
    std::map<uint16_t, std::string> by_id;
    std::vector<std::unique_ptr<Package>> others;
    auto other = [&](uint16_t id) -> Package* {
        for (auto& o : others) if (o->id == id) return o.get();
        if (by_id.empty())
            for (const std::string& n : names)
                if (FILE* f = std::fopen((n + ".pkg").c_str(), "rb")) {
                    uint16_t h[3] = {};
                    if (std::fread(h, 2, 3, f) == 3) by_id[h[2]] = n;
                    std::fclose(f);
                }
        const auto it = by_id.find(id);
        if (it == by_id.end()) return nullptr;
        const size_t us = it->second.rfind('_');
        auto o = std::make_unique<Package>();
        if (!open_package(it->second.substr(0, us), uint16_t(std::atoi(it->second.c_str() + us + 1)), *o)) return nullptr;
        if (others.size() >= 4) others.erase(others.begin());
        others.push_back(std::move(o));
        return others.back().get();
    };
    for (size_t n; (n = (share ? *share : own)++) < names.size();) {
        const std::string& name = names[n];
        const size_t us = name.rfind('_');
        Package p;
        if (!open_package(name.substr(0, us), uint16_t(std::atoi(name.c_str() + us + 1)), p)) {
            ++s.bad_packages;
            continue;
        }
        ++s.packages;
        if (!share && s.packages % 100 == 0) log("pkg scan: %u packages, %u shaders so far", s.packages, s.shaders);
        for (uint32_t i = 0; i < p.entries.size(); ++i) {
            const Entry& e = p.entries[i];
            if (e.type() != 32) continue;  // shader headers: 32:<kind> -> 1:<kind> payload (GCN program)
            const uint32_t kind = e.subtype();
            ++s.headers[kind];
            if (wanted && !wanted(kind)) continue;
            const uint32_t ref = e.reference;
            if (ref == 0xFFFFFFFF || ref < 0x80800000u) {
                ++s.bad;
                continue;
            }
            const uint16_t in = uint16_t((ref - 0x80800000u) >> 13);  // (the package its program is in)
            if (in != p.id) ++s.external;
            Package* q = in == p.id ? &p : other(in);
            const uint32_t pi = ref & 0x1FFF;
            if (!q || pi >= q->entries.size() || q->entries[pi].type() != 1) {
                ++s.bad;
                continue;
            }
            ShaderEntry se;
            se.kind = kind;
            se.package = p.id, se.index = i;
            if (!p.read(e, se.header) || !q->read(q->entries[pi], se.code)) {
                ++s.bad;
                continue;
            }
            ++s.shaders;
            s.bytes += se.code.size();
            if (each) each(se);
        }
    }
    return s;
}

// ---------------------------------------------------------------------------- first-launch shader compile

namespace {
constexpr uint32_t kVertexKind = 9, kPixelKind = 8;

// A stored shader as the engine's object: the header with its program (and, for a vertex shader, its fetch
// shader) addresses filled in, as the engine's loader does (docs/native-renderer-design.md).
struct BuiltShader {
    std::vector<uint8_t> mem;
    const uint8_t* obj = nullptr;
};
bool build_object(const ShaderEntry& e, BuiltShader& b) {
    const bool vs = e.kind == kVertexKind;
    const size_t hsize = (e.header.size() + 0xFF + 64) & ~size_t(0xFF);
    b.mem.assign(hsize + e.code.size() + 0x200, 0);
    uint8_t* base = reinterpret_cast<uint8_t*>((uintptr_t(b.mem.data()) + 0xFF) & ~uintptr_t(0xFF));
    uint8_t* obj = base;
    uint8_t* prog = base + hsize;
    std::memcpy(obj, e.header.data(), e.header.size());
    std::memcpy(prog, e.code.data(), e.code.size());
    uint8_t* gs = obj + (vs ? 0x14 : 0);
    if (e.header.size() < size_t(gs - obj) + 0x30) return false;
    const uint64_t a = uint64_t(prog);
    const uint32_t lo = uint32_t(a >> 8), hi = uint32_t(a >> 40);
    std::memcpy(gs + 8, &lo, 4), std::memcpy(gs + 12, &hi, 4);
    if (vs) {
        uint32_t fetch_off;
        std::memcpy(&fetch_off, obj + 4, 4);
        if (fetch_off >= e.code.size()) return false;
        const uint64_t f = a + fetch_off;
        std::memcpy(obj + 8, &f, 8);
    }
    b.obj = obj;
    return true;
}
}  // namespace

}  // namespace d1::pkg

#include "../gfx/check/shader_check.h"
#include "os.h"
#include "../gfx/render_api.h"
#include "../gfx/recompile.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace d1::pkg {

namespace {
// Every program, recompiled, run against the original (the GCN interpreter) on this GPU, on a Vulkan device of its
// own: a development test, asked for with D1_NG_SHADER_CHECK=1 and never part of play (B0364: it shares the GPU with
// the game, and a program that does not end resets the GPU for both). docs/native-shaders.md, "Checked on the
// player's GPU". The result: the log's summary and shader-check.txt in the cache folder, every program that differs
// named.
void check_shaders(const std::string& app0, const std::string& cache_dir) {
    if (const char* e = std::getenv("D1_NG_SHADER_CHECK"); !e || *e != '1') return;
    gcn::check::Session ck;
    char err[256] = {};
    if (!ck.init(err, sizeof err)) {
        log("shader check: no Vulkan device for it (%s)", err);
        return;
    }
    const std::string marker = cache_dir + "/checked";
    const std::string want = gcn::recompiler_build_id() + "|" + ck.device() + "\n";
    if (FILE* f = std::fopen(marker.c_str(), "rb")) {
        char buf[512] = {};
        const size_t n = std::fread(buf, 1, sizeof buf - 1, f);
        std::fclose(f);
        if (std::string(buf, n) == want) {
            log("shader check: done on an earlier launch (this build, this GPU and driver): %s/shader-check.txt", cache_dir.c_str());
            return;
        }
    }
    os::background_thread();  // (a check for the log: the game does not wait for it, nor share its cores with it)
    log("shader check: every shader against the original on %s, in the background", ck.device().c_str());
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t n[3] = {}, by_stage[2][3] = {};
    std::map<std::string, uint64_t> why_not;
    std::vector<std::string> differ;
    std::unordered_set<uint64_t> seen;
    bool lost = false;
    scan_shaders(app0, [&](const ShaderEntry& e) {
        if (lost) return;
        uint64_t h = 1469598103934665603ull ^ e.kind;
        for (uint8_t c : e.code) h = (h ^ c) * 1099511628211ull;
        for (uint8_t c : e.header) h = (h ^ c) * 1099511628211ull;
        if (!seen.insert(h).second) return;
        const bool vs = e.kind == 9;
        const auto o = ck.run(e.code, e.header, vs, uint32_t(h), 1);
        ++n[o.kind], ++by_stage[vs][o.kind];
        char name[64];
        std::snprintf(name, sizeof name, "k%u_%016llx", e.kind, (unsigned long long)h);
        if ((lost = o.lost)) log("shader check: STOPPED at %s (package %u, entry %u): %s", name, e.package, e.index, o.why.c_str());
        if (o.kind == gcn::check::Outcome::Differ) {
            differ.push_back(std::string(name) + " (package " + std::to_string(e.package) + ", entry " + std::to_string(e.index) + "): " + o.why);
            if (differ.size() <= 20) log("shader check: DIFFERS %s", differ.back().c_str());
        } else if (o.kind == gcn::check::Outcome::NotChecked) ++why_not[o.why];
        if ((n[0] + n[1] + n[2]) % 2000 == 0)
            log("shader check: %llu programs, %llu differ (%.0f s)", (unsigned long long)(n[0] + n[1] + n[2]), (unsigned long long)n[1],
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }, [](uint32_t kind) { return kind == 8 || kind == 9; });
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    log("shader check on %s: %llu programs checked, %llu match, %llu differ (vertex %llu/%llu, pixel %llu/%llu match); "
        "%llu not checked; %.0f s",
        ck.device().c_str(), (unsigned long long)(n[0] + n[1]), (unsigned long long)n[0], (unsigned long long)n[1],
        (unsigned long long)by_stage[1][0], (unsigned long long)(by_stage[1][0] + by_stage[1][1]), (unsigned long long)by_stage[0][0],
        (unsigned long long)(by_stage[0][0] + by_stage[0][1]), (unsigned long long)n[2], secs);
    if (FILE* f = std::fopen((cache_dir + "/shader-check.txt").c_str(), "wb")) {
        std::fprintf(f, "%s%llu checked, %llu match, %llu differ, %llu not checked\n", want.c_str(), (unsigned long long)(n[0] + n[1]),
                     (unsigned long long)n[0], (unsigned long long)n[1], (unsigned long long)n[2]);
        for (const auto& d : differ) std::fprintf(f, "DIFFERS %s\n", d.c_str());
        for (const auto& [w, c] : why_not) std::fprintf(f, "%8llu not checked: %s\n", (unsigned long long)c, w.c_str());
        std::fclose(f);
    }
    if (FILE* f = lost ? nullptr : std::fopen(marker.c_str(), "wb")) {
        std::fwrite(want.data(), 1, want.size(), f);
        std::fclose(f);
    }
}
}  // namespace

namespace {
bool marked(const std::string& path, const std::string& want) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[512] = {};
    const size_t n = std::fread(buf, 1, sizeof buf - 1, f);
    std::fclose(f);
    return std::string(buf, n) == want;
}
void mark(const std::string& path, const std::string& text) {
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}
double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}
constexpr const char* kPreparing = "Preparing shaders, once for this version";

bool convert_all_shaders(const std::string& app0, const std::string& cache_dir, const Progress& progress) {
    const std::string marker = cache_dir + "/converted", want = gcn::recompiler_build_id() + "\n";
    uint64_t shaders = 0, bytes = 0;
    ng::shader_library_state(shaders, bytes);
    if (shaders && marked(marker, want)) return true;
    const auto t0 = std::chrono::steady_clock::now();
    const size_t packages = package_names(app0).size();
    log("shaders: converting the game's, once for this build (%zu packages)", packages);
    std::atomic<size_t> next{0};
    std::atomic<uint32_t> programs{0}, made{0}, failed{0}, running{0};
    std::mutex m;
    std::unordered_set<uint64_t> seen;
    std::vector<std::thread> pool;
    for (unsigned t = 0, n = std::max(1u, std::thread::hardware_concurrency()); t < n; ++t) {
        ++running;
        pool.emplace_back([&] {
            {
                ng::ShaderConverter out;
                scan_shaders(app0, [&](const ShaderEntry& e) {
                    uint64_t h = 1469598103934665603ull ^ e.kind;
                    for (uint8_t c : e.code) h = (h ^ c) * 1099511628211ull;
                    for (uint8_t c : e.header) h = (h ^ c) * 1099511628211ull;
                    {
                        std::lock_guard lk(m);
                        if (!seen.insert(h).second) return;
                    }
                    BuiltShader b;
                    const int r = build_object(e, b) ? out.convert(b.obj, e.kind == kVertexKind) : -1;
                    ++programs;
                    if (r < 0) ++failed;
                    else made += uint32_t(r);
                }, [](uint32_t kind) { return kind == kVertexKind || kind == kPixelKind; }, &next);
            }
            --running;
        });
    }
    bool go_on = true;
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        char line[64];
        std::snprintf(line, sizeof line, "Step 1 of 2: %zu%%", std::min(next.load(), packages) * 100 / std::max<size_t>(packages, 1));
        if (!progress(kPreparing, line)) go_on = false, next = packages;
    }
    for (auto& t : pool) t.join();
    ng::shader_library_state(shaders, bytes);
    log("shaders: %u programs converted, %u unusable; %u made, the library holds %llu (%.1f MiB), %.1f s", programs - failed, failed.load(),
        made.load(), (unsigned long long)shaders, double(bytes) / 1048576.0, seconds_since(t0));
    if (go_on) mark(marker, want);
    return go_on;
}

// The driver's code, too, is all made before the game starts. It was made behind the running game: a level reached before the end
// had half of the processor, and each shader that wasn't there yet held its frame up for 30 to 200 ms (B0394).
bool compile_all_shaders(const std::string& cache_dir, const Progress& progress) {
    std::remove((cache_dir + "/native_pipelines.bin.specs.v6").c_str());  // (held each pipeline again and again: B0285)
    const std::string marker = cache_dir + "/precompiled", want = gcn::recompiler_build_id() + "|" + ng::gpu_name() + "|" + ng::driver_id() + "\n";
    if (marked(marker, want)) {
        log("shader precompile: done on an earlier launch (this build, this GPU)");
        return true;
    }
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t shaders = 0, bytes = 0;
    ng::shader_library_state(shaders, bytes);
    std::atomic<uint32_t> part{0}, done{0}, running{0};
    std::atomic<bool> go_on{true};
    std::vector<std::thread> pool;
    for (unsigned t = 0, n = std::max(1u, std::thread::hardware_concurrency()); t < n; ++t) {
        ++running;
        pool.emplace_back([&] {
            while (go_on && ng::precompile_shaders(part++, done)) {}
            --running;
        });
    }
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        char line[64];
        std::snprintf(line, sizeof line, "Step 2 of 2: %llu%%", (unsigned long long)std::min<uint64_t>(100, uint64_t(done) * 100 / std::max<uint64_t>(shaders, 1)));
        if (!progress(kPreparing, line)) go_on = false;
    }
    for (auto& t : pool) t.join();
    log("shader precompile: %u shaders compiled by the driver in %.0f s", done.load(), seconds_since(t0));
    ng::save_precompiled();  // (first: the mark says that they are on the disk)
    if (go_on) mark(marker, want);
    return go_on;
}
}  // namespace

bool prepare_shaders(const std::string& app0, const std::string& cache_dir, const Progress& progress) {
    if (!convert_all_shaders(app0, cache_dir, progress) || !compile_all_shaders(cache_dir, progress)) return false;
    ng::hold_shader_library();  // (now that it is complete)
    std::thread([app0, cache_dir] { check_shaders(app0, cache_dir); }).detach();
    return true;
}

}  // namespace d1::pkg

