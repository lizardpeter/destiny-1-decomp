#include "shader_library.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <zstd.h>

#include "../content_hash.h"

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {

ShaderVariant ShaderVariant::for_slots(uint16_t mask) const {
    ShaderVariant v = *this;
    for (int i = 0; i < 16; ++i)
        if (!(mask >> i & 1)) v.dims[size_t(i)] = gcn::TexDim::Tex2D, v.kinds[size_t(i)] = 0;
    return v;
}

gcn::ShaderDesc shader_desc(const GnmShader& g, bool vs, const ShaderVariant& v, bool fixed, const GnmShader* vertex) {
    gcn::ShaderDesc d;
    d.stage = vs ? gcn::Stage::Vertex : gcn::Stage::Pixel;
    d.code = g.code, d.code_size = g.code_size, d.slots = g.slots, d.user_sgprs = g.user_sgprs;
    d.ps_input_addr = g.ps_input_addr, d.col_format = g.col_format, d.fetch = g.fetch, d.fetch_size = g.fetch_size;
    for (size_t i = 0; i < 16; ++i) d.tex_dims[i] = v.dims[i], d.tex_kind[i] = v.kinds[i];
    d.uint_inputs = v.uint_in, d.sint_inputs = v.sint_in, d.scaled_inputs = v.scaled_in;
    if (fixed && vs) {
        std::memset(d.export_location, 0xFE, sizeof d.export_location);  // exports without a semantic: dropped
        d.zero_outputs = (1u << kSemanticCount) - 1;
        for (uint16_t e : g.semantics) {
            const uint32_t loc = (e & 0xFF) - kSemanticBase;
            d.export_location[e >> 8 & 0x1F] = uint8_t(loc);
            d.zero_outputs &= ~(1u << loc);
        }
    } else if (!vs) {
        d.remap_inputs = true;
        std::memset(d.input_location, 0xFF, sizeof d.input_location);
        for (size_t i = 0; i < g.semantics.size() && i < 32; ++i) {
            if (fixed) d.input_location[i] = uint8_t((g.semantics[i] & 0xFF) - kSemanticBase);
            else if (vertex)
                for (uint16_t e : vertex->semantics)
                    if ((e & 0xFF) == (g.semantics[i] & 0xFF)) d.input_location[i] = uint8_t(e >> 8 & 0x1F);
        }
    }
    return d;
}

// ------------------------------------------------------------------------------------------ the file

std::string ShaderLibrary::id() { return "D1SHADERS5\n" + gcn::recompiler_build_id() + "\n"; }

void ShaderLibrary::index(uint64_t records_at, const Record& r) {
    places_[r.key] = {records_at + r.offset, r.packed, r.raw};
    slots_[r.code] = r.slots;
}

bool ShaderLibrary::visit_file(const std::string& path, const std::function<void(uint64_t, bool, const gcn::Result&)>& each) {
    std::ifstream file(path, std::ios::binary);
    std::string version, build;
    // The stored compiler hash can differ across host toolchains. The format
    // version and read_result, not the host build ID, govern deserialization.
    if (!std::getline(file, version) || version != "D1SHADERS5" || !std::getline(file, build) || build.empty()) return false;
    size_t count = 0;
    while (file.peek() != EOF) {
        Head h{};
        if (!file.read(reinterpret_cast<char*>(&h), sizeof h) || h.magic != kMagic ||
            !h.records || h.records > (1u << 20) || h.bytes > (128u << 20)) return false;
        std::vector<Record> records(h.records);
        std::vector<uint8_t> data(h.bytes);
        if (!file.read(reinterpret_cast<char*>(records.data()), records.size() * sizeof(Record)) ||
            !file.read(reinterpret_cast<char*>(data.data()), data.size())) return false;
        for (const auto& r : records) {
            gcn::Result program;
            if (!r.packed || !r.raw || r.raw > (128u << 20) || r.vertex > 1 ||
                uint64_t(r.offset) + r.packed > data.size() || !unpack(data.data() + r.offset, r, program)) return false;
            each(r.key, r.vertex != 0, program);
            ++count;
        }
    }
    return count && file.eof() && !file.bad();
}

void ShaderLibrary::open(const std::string& path) {
    std::lock_guard lk(m_);
    path_ = path;
    const std::string want = id();
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(path, ec);
    FILE* f = ec ? nullptr : std::fopen(path.c_str(), "rb");
    std::string have(want.size(), '\0');
    if (f && (std::fread(have.data(), 1, have.size(), f) != have.size() || have != want)) {
        log("shader library: %s is another build's: converting again", path.c_str());
        std::fclose(f), f = nullptr;
    }
    if (!f) {
        if (FILE* n = std::fopen(path.c_str(), "wb")) {
            std::fwrite(want.data(), 1, want.size(), n);
            std::fclose(n);
        }
        end_ = want.size();
        return;
    }
    uint64_t at = want.size();
    std::vector<Record> recs;
    for (Head h; at + sizeof h <= size && std::fread(&h, sizeof h, 1, f) == 1;) {
        const uint64_t records_at = at + sizeof h + uint64_t(h.records) * sizeof(Record);
        if (h.magic != kMagic || records_at + h.bytes > size) break;
        recs.resize(h.records);
        if (std::fread(recs.data(), sizeof(Record), recs.size(), f) != recs.size()) break;
        for (const Record& r : recs) index(records_at, r);
        chunks_.push_back({at + sizeof h, h.bytes, h.records});
        at = records_at + h.bytes;
        if (std::fseek(f, long(h.bytes), SEEK_CUR)) break;
    }
    std::fclose(f);
    end_ = at;
    if (at != size) std::filesystem::resize_file(path, at, ec);  // (cut short by a crash while writing)
    log("shader library: %zu converted shaders, %.1f MiB%s", places_.size(), double(at) / 1048576.0, at != size ? " (the last chunk was cut short: dropped)" : "");
}

ShaderLibrary::~ShaderLibrary() {
    stop_ = true;
    if (holder_.joinable()) holder_.join();
    if (file_) std::fclose(file_);
}

void ShaderLibrary::hold() {
    std::lock_guard lk(m_);
    if (holder_.joinable() || !end_ || path_.empty()) return;
    bytes_.resize(end_);
    holder_ = std::thread([this, path = path_] {
        const auto t0 = std::chrono::steady_clock::now();
        FILE* const f = std::fopen(path.c_str(), "rb");
        uint64_t at = 0;
        while (f && !stop_ && at < bytes_.size()) {
            const size_t n = std::fread(bytes_.data() + at, 1, std::min<uint64_t>(4u << 20, bytes_.size() - at), f);
            if (!n) break;
            held_.store(at += n, std::memory_order_release);
        }
        if (f) std::fclose(f);
        if (!stop_) log("shader library: %.1f of %.1f MiB in memory after %.1f s", double(at) / 1048576.0, double(bytes_.size()) / 1048576.0,
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    });
}

bool ShaderLibrary::read(uint64_t at, void* out, size_t n) const {
    if (at + n <= held()) return std::memcpy(out, bytes_.data() + at, n), true;
    std::lock_guard lk(file_m_);
    if (!file_) file_ = std::fopen(path_.c_str(), "rb");
    return file_ && !std::fseek(file_, long(at), SEEK_SET) && std::fread(out, 1, n, file_) == n;
}

bool ShaderLibrary::unpack(const uint8_t* packed, const Record& r, gcn::Result& out) {
    static thread_local std::vector<uint8_t> raw;
    raw.resize(r.raw);
    return ZSTD_decompress(raw.data(), raw.size(), packed, r.packed) == raw.size() && gcn::read_result(raw.data(), raw.size(), out);
}

uint32_t ShaderLibrary::chunk_count() const {
    std::lock_guard lk(m_);
    return uint32_t(chunks_.size());
}

bool ShaderLibrary::read_chunk(uint32_t i, const std::function<void(bool vs, const gcn::Result&)>& each) const {
    Chunk c;
    {
        std::lock_guard lk(m_);
        if (i >= chunks_.size()) return false;
        c = chunks_[i];
    }
    std::vector<Record> recs(c.records);
    std::vector<uint8_t> packed(c.bytes);
    if (!read(c.at, recs.data(), recs.size() * sizeof(Record)) || !read(c.at + recs.size() * sizeof(Record), packed.data(), packed.size())) return false;
    for (const Record& r : recs) {
        gcn::Result res;
        if (uint64_t(r.offset) + r.packed <= packed.size() && unpack(packed.data() + r.offset, r, res)) each(r.vertex != 0, res);
    }
    return true;
}

bool ShaderLibrary::find(uint64_t key, gcn::Result& out) const {
    Record r{};
    uint64_t at;
    {
        std::lock_guard lk(m_);
        const auto it = places_.find(key);
        if (it == places_.end()) return false;
        at = it->second.at, r.packed = it->second.packed, r.raw = it->second.raw;
    }
    std::vector<uint8_t> packed(r.packed);
    return read(at, packed.data(), packed.size()) && unpack(packed.data(), r, out);
}

bool ShaderLibrary::has(uint64_t key) const {
    std::lock_guard lk(m_);
    return places_.count(key) != 0;
}

bool ShaderLibrary::slots(uint64_t content, bool vs, uint16_t& mask) const {
    std::lock_guard lk(m_);
    const auto it = slots_.find(mix(content, vs));
    if (it == slots_.end()) return false;
    mask = it->second;
    return true;
}

size_t ShaderLibrary::size() const {
    std::lock_guard lk(m_);
    return places_.size();
}

uint64_t ShaderLibrary::file_bytes() const {
    std::lock_guard lk(m_);
    return end_;
}

void ShaderLibrary::Writer::add(uint64_t key, uint64_t content, bool vs, const gcn::Result& r) {
    const std::vector<uint8_t> raw = gcn::write_result(r);
    const size_t at = data_.size();
    data_.resize(at + ZSTD_compressBound(raw.size()));
    const size_t n = ZSTD_compress(data_.data() + at, data_.size() - at, raw.data(), raw.size(), 3);
    data_.resize(ZSTD_isError(n) ? at : at + n);
    if (ZSTD_isError(n)) return;
    index_.push_back({key, mix(content, vs), uint32_t(at), uint32_t(n), uint32_t(raw.size()), r.tex_mask, vs, 0});
    if (data_.size() >= (1u << 20)) flush();
}

void ShaderLibrary::Writer::flush() {
    if (index_.empty()) return;
    const Head h{kMagic, uint32_t(index_.size()), uint32_t(data_.size()), 0};
    {
        std::lock_guard lk(l_.m_);
        FILE* f = l_.path_.empty() ? nullptr : std::fopen(l_.path_.c_str(), "rb+");
        if (f) {
            bool ok = !std::fseek(f, long(l_.end_), SEEK_SET) && std::fwrite(&h, sizeof h, 1, f) == 1 &&
                      std::fwrite(index_.data(), sizeof(Record), index_.size(), f) == index_.size() &&
                      std::fwrite(data_.data(), 1, data_.size(), f) == data_.size();
            ok &= std::fclose(f) == 0;
            if (ok) {
                const uint64_t records_at = l_.end_ + sizeof h + index_.size() * sizeof(Record);
                for (const Record& r : index_) l_.index(records_at, r);
                l_.chunks_.push_back({l_.end_ + sizeof h, h.bytes, h.records});
                l_.end_ = records_at + h.bytes;
            }
        }
    }
    index_.clear(), data_.clear();
}

// ------------------------------------------------------------------------------------------ ahead of time

namespace {
// The variants a program is drawn with, by its code (`flat`: its conversion with every texture taken as 2D and
// float, which says what it reads): the shape and format each read is made for, and, for a slot that is only read
// at the fragment's own pixel, the attachment read in place (attachment 1, the G-buffer's normals: the only one
// the engine's passes sample while writing it).
std::vector<ShaderVariant> variants_of(const gcn::Result& flat) {
    ShaderVariant v;
    for (size_t s = 0; s < 16; ++s) v.dims[s] = gcn::TexDim(flat.tex_shapes[s]), v.kinds[s] = flat.tex_formats[s];
    v.uint_in = flat.uint_reads, v.sint_in = flat.sint_reads;
    std::vector<ShaderVariant> all{v};
    for (size_t s = 0; s < 16; ++s) {
        if (flat.tex_maybe_2d >> s & 1) all.push_back(v), all.back().dims[s] = gcn::TexDim::Tex2D;
        if (flat.own_pixel_mask >> s & 1 && v.dims[s] == gcn::TexDim::Tex2D && !v.kinds[s]) all.push_back(v), all.back().kinds[s] = 3 + 1;
    }
    return all;
}
}  // namespace

int convert_shader(const ShaderLibrary& lib, ShaderLibrary::Writer& out, const GnmShader& g, bool vs) {
    const uint64_t content = shader_content(g);
    if (!content || !fixed_semantics(g)) return -1;  // (none such in the packages)
    int made = 0;
    gcn::Result flat;
    const uint64_t flat_key = shader_key(content, vs, {}, true, 0);
    if (!lib.find(flat_key, flat)) {
        flat = gcn::recompile(shader_desc(g, vs, {}, true, nullptr));
        if (flat.spirv.empty()) return -1;
        out.add(flat_key, content, vs, flat), ++made;
    }
    for (const ShaderVariant& v : variants_of(flat)) {
        const uint64_t key = shader_key(content, vs, v, true, 0);
        if (key == flat_key || lib.has(key)) continue;
        const gcn::Result r = gcn::recompile(shader_desc(g, vs, v, true, nullptr));
        if (!r.spirv.empty()) out.add(key, content, vs, r), ++made;
    }
    return made;
}

}  // namespace d1::nb
