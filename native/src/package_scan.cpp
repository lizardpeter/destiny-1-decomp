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
#include "hle.h"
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
                  const std::function<bool(uint32_t kind)>& wanted) {
    Scan s;
    for (const std::string& name : package_names(app0)) {
        const size_t us = name.rfind('_');
        Package p;
        if (!open_package(name.substr(0, us), uint16_t(std::atoi(name.c_str() + us + 1)), p)) {
            ++s.bad_packages;
            continue;
        }
        ++s.packages;
        if (s.packages % 100 == 0) log("pkg scan: %u packages, %u shaders so far", s.packages, s.shaders);
        for (uint32_t i = 0; i < p.entries.size(); ++i) {
            const Entry& e = p.entries[i];
            if (e.type() != 32) continue;  // shader headers: 32:<kind> -> 1:<kind> payload (GCN program)
            const uint32_t kind = e.subtype();
            ++s.headers[kind];
            if (wanted && !wanted(kind)) continue;
            const uint32_t ref = e.reference;
            if (ref == 0xFFFFFFFF || (ref >> 13) != ((0x80800000u + (uint32_t(p.id) << 13)) >> 13)) {
                ++s.external;
                continue;  // payload in another package (scanned there)
            }
            const uint32_t pi = ref & 0x1FFF;
            if (pi >= p.entries.size() || p.entries[pi].type() != 1) {
                ++s.bad;
                continue;
            }
            ShaderEntry se;
            se.kind = kind;
            se.package = p.id, se.index = i;
            if (!p.read(e, se.header) || !p.read(p.entries[pi], se.code)) {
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
#include "../gfx/nrender.h"
#include "../gfx/recompile.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace d1::pkg {

namespace {
// Every program, recompiled, run against the original (the GCN interpreter) on this GPU: once per
// recompiler build and GPU driver, after the precompile, in the background on a Vulkan device of its own
// (docs/native-shaders.md, "Checked on the player's GPU"). The result: the log's summary and
// shader-check.txt in the cache folder, every program that differs named.
void check_shaders(const std::string& app0, const std::string& cache_dir) {
    if (const char* e = std::getenv("D1_NG_SHADER_CHECK"); e && *e == '0') return;  // (test switch: skip it)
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
    log("shader check: every shader against the original on %s, in the background", ck.device().c_str());
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t n[3] = {}, by_stage[2][3] = {};
    std::map<std::string, uint64_t> why_not;
    std::vector<std::string> differ;
    std::unordered_set<uint64_t> seen;
    scan_shaders(app0, [&](const ShaderEntry& e) {
        uint64_t h = 1469598103934665603ull ^ e.kind;
        for (uint8_t c : e.code) h = (h ^ c) * 1099511628211ull;
        for (uint8_t c : e.header) h = (h ^ c) * 1099511628211ull;
        if (!seen.insert(h).second) return;
        const bool vs = e.kind == 9;
        const auto o = ck.run(e.code, e.header, vs, uint32_t(h), 1);
        ++n[o.kind], ++by_stage[vs][o.kind];
        char name[64];
        std::snprintf(name, sizeof name, "k%u_%016llx", e.kind, (unsigned long long)h);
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
    if (FILE* f = std::fopen(marker.c_str(), "wb")) {
        std::fwrite(want.data(), 1, want.size(), f);
        std::fclose(f);
    }
}
}  // namespace

void start_shader_precompile(const std::string& app0, const std::string& cache_dir) {
    const std::string marker = cache_dir + "/precompiled";
    const std::string want = gcn::recompiler_build_id() + "|" + ng::gpu_name() + "\n";
    if (FILE* f = std::fopen(marker.c_str(), "rb")) {
        char buf[512] = {};
        const size_t n = std::fread(buf, 1, sizeof buf - 1, f);
        std::fclose(f);
        if (std::string(buf, n) == want) {
            log("shader precompile: done on an earlier launch (this build, this GPU)");
            std::thread([app0, cache_dir] { check_shaders(app0, cache_dir); }).detach();
            return;
        }
    }
    std::thread([app0, cache_dir, marker, want] {
        const auto t0 = std::chrono::steady_clock::now();
        std::mutex m;
        std::condition_variable cv;
        std::deque<ShaderEntry> work;
        bool done_reading = false;
        std::atomic<uint32_t> compiled{0}, failed{0};
        const unsigned nthreads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u);
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < nthreads; ++t)
            pool.emplace_back([&] {
                for (;;) {
                    ShaderEntry e;
                    {
                        std::unique_lock lk(m);
                        cv.wait(lk, [&] { return !work.empty() || done_reading; });
                        if (work.empty()) return;
                        e = std::move(work.front());
                        work.pop_front();
                    }
                    cv.notify_all();
                    BuiltShader b;
                    if (!build_object(e, b)) {
                        ++failed;
                        continue;
                    }
                    ng::precompile_shader(b.obj, e.kind == kVertexKind);
                    const uint32_t n = ++compiled;
                    if (n % 1000 == 0)
                        log("shader precompile: %u shaders (%.0f s)", n,
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                }
            });
        std::unordered_set<uint64_t> seen;
        const Scan s = scan_shaders(app0, [&](const ShaderEntry& e) {
            uint64_t h = 1469598103934665603ull ^ e.kind;
            for (uint8_t c : e.code) h = (h ^ c) * 1099511628211ull;
            for (uint8_t c : e.header) h = (h ^ c) * 1099511628211ull;
            if (!seen.insert(h).second) return;
            std::unique_lock lk(m);
            cv.wait(lk, [&] { return work.size() < 256; });
            work.push_back(e);
            lk.unlock();
            cv.notify_all();
        }, [](uint32_t kind) { return kind == kVertexKind || kind == kPixelKind; });
        {
            std::lock_guard lk(m);
            done_reading = true;
        }
        cv.notify_all();
        for (auto& t : pool) t.join();
        log("shader precompile: %u shaders compiled, %u unusable, from %u packages in %.0f s",
            compiled.load(), failed.load(), s.packages,
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        if (FILE* f = std::fopen(marker.c_str(), "wb")) {
            std::fwrite(want.data(), 1, want.size(), f);
            std::fclose(f);
        }
        check_shaders(app0, cache_dir);
    }).detach();
}

}  // namespace d1::pkg

