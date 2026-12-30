// The game's shaders, converted: every pixel and vertex program of the packages as SPIR-V, in one file next
// to the pipeline cache, made before the game starts (native/src/package_scan.cpp) and read when a shader is
// first drawn. A shader's place in it is named by its content alone, so the file is the same in every run.
//
// The file: the recompiler's build id, then chunks. A chunk is an index (key, code, slots, place of each
// record) and its records, each packed on its own: starting reads the indexes, and hold() the rest, so that a draw's
// shader never waits for the disk (B0399). Chunks are only ever appended; one cut short by a crash is dropped at the next start.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../recompile.h"
#include "../content_hash.h"
#include "engine_shaders.h"

namespace d1::nb {

// What a draw adds to a shader's code: the shapes and number formats of the textures it reads, and vertex
// inputs that are integers.
struct ShaderVariant {
    std::array<gcn::TexDim, 16> dims{};
    std::array<uint8_t, 16> kinds{};
    uint32_t uint_in = 0, sint_in = 0, scaled_in = 0;
    // Only the slots the code reads count.
    ShaderVariant for_slots(uint16_t mask) const;
};

// Shared with the DXIL package loader. No shader compiler or cache I/O
// dependencies are needed to identify a program at asset preparation.
inline uint64_t shader_content(const GnmShader& g) {
    if (!g.code || !g.code_size) return 0;
    uint64_t h = mix(hash_bytes(g.code, g.code_size), g.fetch && g.fetch_size ? hash_bytes(g.fetch, g.fetch_size) : 0);
    h = mix(h, uint64_t(g.user_sgprs) | (uint64_t(g.ps_input_addr) << 32));
    h = mix(h, g.col_format);
    for (const auto& u : g.slots)
        h = mix(h, uint64_t(u.type) | uint64_t(u.api_slot) << 8 | uint64_t(u.start_reg) << 16 | uint64_t(u.flags) << 24);
    h = mix(h, g.slots.size());
    for (uint16_t semantic : g.semantics) h = mix(h, semantic);
    return mix(h, g.semantics.size()) | 1ull;
}

inline uint64_t shader_key(uint64_t content, bool vs, const ShaderVariant& v, bool fixed, uint64_t link) {
    uint64_t k = mix(mix(content, vs), hash_bytes(v.dims.data(), sizeof v.dims));
    k = mix(mix(k, hash_bytes(v.kinds.data(), sizeof v.kinds)), uint64_t(v.uint_in) | uint64_t(v.sint_in) << 32);
    if (v.scaled_in) k = mix(k, v.scaled_in);
    return mix(k, fixed ? 0x5E3Aull : (vs ? 0 : link));
}

gcn::ShaderDesc shader_desc(const GnmShader& g, bool vs, const ShaderVariant& v, bool fixed, const GnmShader* vertex);

class ShaderLibrary {
public:
    ShaderLibrary() = default;
    ShaderLibrary(const ShaderLibrary&) = delete;
    ~ShaderLibrary();
    // Offline compilers must never repair, replace or truncate the input library.
    static bool visit_file(const std::string& path, const std::function<void(uint64_t, bool, const gcn::Result&)>& each);
    void open(const std::string& path);  // reads the index; a file of another recompiler is started over
    // Reads all of the file into memory, on a thread of its own: some 250 MiB, still packed. Until a part is there it
    // comes from the file. What is appended later stays with the file.
    void hold();
    uint64_t held() const { return held_.load(std::memory_order_acquire); }  // bytes in memory so far
    bool find(uint64_t key, gcn::Result& out) const;
    bool has(uint64_t key) const;
    // The texture slots a program reads, if any variant of it is in the library.
    bool slots(uint64_t content, bool vs, uint16_t& mask) const;
    size_t size() const;
    uint64_t file_bytes() const;
    // Everything in it, chunk by chunk.
    uint32_t chunk_count() const;
    bool read_chunk(uint32_t i, const std::function<void(bool vs, const gcn::Result&)>& each) const;

    // Records gathered by one thread, appended to the file as whole chunks.
    class Writer {
    public:
        explicit Writer(ShaderLibrary& l) : l_(l) {}
        ~Writer() { flush(); }
        void add(uint64_t key, uint64_t content, bool vs, const gcn::Result& r);
        void flush();
        bool empty() const { return index_.empty(); }
        size_t bytes() const { return data_.size(); }
        void swap(Writer& o) { index_.swap(o.index_), data_.swap(o.data_); }

    private:
        friend class ShaderLibrary;
        ShaderLibrary& l_;
        struct Record { uint64_t key, code; uint32_t offset, packed, raw; uint16_t slots; uint8_t vertex, pad; };
        std::vector<Record> index_;
        std::vector<uint8_t> data_;
    };

private:
    using Record = Writer::Record;
    static_assert(sizeof(Record) == 32);
    struct Chunk { uint64_t at; uint32_t bytes, records; };  // (at: its index; bytes: its records)
    struct Head { uint32_t magic, records, bytes, pad; };
    static constexpr uint32_t kMagic = 0x4B435344;  // "DSCK"
    static std::string id();
    void index(uint64_t records_at, const Record& r);
    bool read(uint64_t at, void* out, size_t n) const;
    static bool unpack(const uint8_t* packed, const Record& r, gcn::Result& out);

    mutable std::mutex m_;
    std::string path_;
    uint64_t end_ = 0;  // where the next chunk goes
    struct Place { uint64_t at; uint32_t packed, raw; };
    std::unordered_map<uint64_t, Place> places_;
    std::unordered_map<uint64_t, uint16_t> slots_;
    std::vector<Chunk> chunks_;
    mutable std::mutex file_m_;
    mutable std::FILE* file_ = nullptr;  // (for reading, opened at the first read)
    std::vector<uint8_t> bytes_;         // the file's first ones; the first held_ are there
    std::atomic<uint64_t> held_{0};
    std::atomic<bool> stop_{false};
    std::thread holder_;
};

// One program converted ahead of time, in each variant its code can be drawn with. Returns how many were made
// (0: all in the library already), -1 if the program cannot be used.
int convert_shader(const ShaderLibrary& lib, ShaderLibrary::Writer& out, const GnmShader& g, bool vs);

}  // namespace d1::nb
