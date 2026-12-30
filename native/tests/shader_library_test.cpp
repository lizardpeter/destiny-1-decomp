// The shader library (backend/shader_library.h): what a program reads, derived from its code alone (the shape and
// number format of its textures), on hand-encoded GCN programs; every variant it is drawn with converted ahead of
// time; and the file: read back by another library, written by several threads, cut short by a crash.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>

#include "backend/shader_library.h"

namespace d1 { void log(const char*, ...) {} }
using namespace d1::nb;
using namespace d1::gcn;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {
constexpr uint32_t V = 256, kMovB32 = 1, kCvtF32U32 = 6, kMulF32 = 8;
constexpr uint32_t kSample = 32, kLoadMip = 1;
uint32_t vop1(uint32_t op, uint32_t dst, uint32_t src) { return 0x3Fu << 25 | dst << 17 | op << 9 | src; }
uint32_t vop2(uint32_t op, uint32_t dst, uint32_t src0, uint32_t src1) { return op << 25 | dst << 17 | src1 << 9 | src0; }
void cubeid(std::vector<uint32_t>& c, uint32_t dst, uint32_t x) {
    c.push_back(0x34u << 26 | 0x144u << 17 | dst);
    c.push_back((V + x) | (V + x + 1) << 9 | (V + x) << 18);
}
void image(std::vector<uint32_t>& c, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t dmask) {
    c.push_back(0x3Cu << 26 | op << 18 | dmask << 8);
    c.push_back(vaddr | vdata << 8 | 2u << 16);  // T# s[8:15] (slot 0), S# s[0:3]
}
void finish(std::vector<uint32_t>& c, uint32_t v) {
    c.push_back(0x3Eu << 26 | 0xF | 1u << 11 | 1u << 12);
    c.push_back(v | (v + 1) << 8 | (v + 2) << 16 | (v + 3) << 24);
    c.push_back(0x17Fu << 23 | 1u << 16);
}
GnmShader program(const std::vector<uint32_t>& code) {
    GnmShader g;
    g.code = reinterpret_cast<const uint8_t*>(code.data()), g.code_size = uint32_t(code.size() * 4);
    g.slots = {{kUsageImmSampler, 0, 0, 0}, {kUsageImmResource, 0, 8, 0}};
    g.user_sgprs = 20, g.ps_input_addr = 1u << 1 | 1u << 8 | 1u << 9;  // v0-1 perspective centre, v2-3 position
    return g;
}
// uv = v[4:5]; v6, the VGPR after them, made of a constant (`third`) and read again after the image (`read_again`)
std::vector<uint32_t> sampled(bool third, bool read_again, bool moved = false) {
    std::vector<uint32_t> c{vop1(kMovB32, 4, V + 0), vop1(kMovB32, 5, V + 1)};
    if (third) c.push_back(vop1(kMovB32, 6, 16));
    if (moved) c.push_back(vop1(0x0C, 9, V + 0));  // (an instruction between)
    image(c, kSample, 10, 4, 0xF);
    if (read_again) c.push_back(vop2(kMulF32, 10, V + 6, 10));
    finish(c, 10);
    return c;
}
std::vector<uint32_t> cube(bool copied) {
    std::vector<uint32_t> c{vop1(kMovB32, 4, V + 0), vop1(kMovB32, 5, V + 1)};
    cubeid(c, copied ? 9 : 6, 0);
    if (copied) c.push_back(vop1(kMovB32, 6, V + 9));
    image(c, kSample, 10, 4, 0xF);
    finish(c, 10);
    return c;
}
std::vector<uint32_t> loaded(bool integer) {
    std::vector<uint32_t> c{vop1(kMovB32, 4, V + 0), vop1(kMovB32, 5, V + 1), vop1(kMovB32, 6, 128)};
    image(c, kLoadMip, 10, 4, 0x1);
    c.push_back(integer ? vop1(kCvtF32U32, 11, V + 10) : vop2(kMulF32, 11, V + 10, 10));
    for (uint32_t v : {10u, 12u, 13u}) c.push_back(vop1(kMovB32, v, V + 11));
    finish(c, 10);
    return c;
}
Result converted(const std::vector<uint32_t>& code) { return recompile(shader_desc(program(code), false, {}, true, nullptr)); }
// Whether a module asks for exact infinities, NaN and signed zeros in 32-bit floats (B0371).
bool keeps_special_floats(const std::vector<uint32_t>& m) {
    for (size_t i = 5; i < m.size() && m[i] >> 16; i += m[i] >> 16)
        if (m[i] == (4u << 16 | 16u /*OpExecutionMode*/) && m[i + 2] == 4461 && m[i + 3] == 32) return true;
    return false;
}
}  // namespace

// Whether the module asks GLSL.std.450 for instruction `want`.
bool asks(const std::vector<uint32_t>& spirv, uint32_t want) {
    for (size_t i = 5; i < spirv.size() && spirv[i] >> 16; i += spirv[i] >> 16)
        if ((spirv[i] & 0xFFFF) == 12 && spirv[i + 4] == want) return true;  // OpExtInst
    return false;
}
// 0.5 for two channels, packed as 16-bit fractions (v_cvt_pknorm_u16_f32) and exported compressed (B0376)
std::vector<uint32_t> packed_export() {
    return {vop1(kMovB32, 4, 240), vop2(0x2E, 5, V + 4, 4), 0x3Eu << 26 | 0xF | 1u << 10 | 1u << 11 | 1u << 12, 5u | 5u << 8,
            0x17Fu << 23 | 1u << 16};
}

int main() {
    {   // a colour export is unpacked as the shader's header says it is packed
        const std::vector<uint32_t> code = packed_export();
        GnmShader half = program(code), fractions = half;
        fractions.col_format = 0x5;
        const auto made = [](const GnmShader& g) { return d1::gcn::recompile(shader_desc(g, false, {}, true, nullptr)); };
        const Result a = made(half), b = made(fractions);
        CHECK(a.problems.empty() && b.problems.empty());
        CHECK(asks(a.spirv, 62) && !asks(a.spirv, 61));  // UnpackHalf2x16
        CHECK(asks(b.spirv, 61) && !asks(b.spirv, 62));  // UnpackUnorm2x16
        CHECK(shader_content(half) != shader_content(fractions));
    }
    CHECK(keeps_special_floats(converted(sampled(false, false)).spirv));
    CHECK(TexDim(converted(sampled(false, false)).tex_shapes[0]) == TexDim::Tex2D);
    CHECK(TexDim(converted(sampled(true, false)).tex_shapes[0]) == TexDim::Tex3D);  // a value made for the read alone
    CHECK(TexDim(converted(sampled(true, true)).tex_shapes[0]) == TexDim::Tex2D);   // a value with another use
    CHECK(TexDim(converted(cube(false)).tex_shapes[0]) == TexDim::Cube);
    CHECK(TexDim(converted(cube(true)).tex_shapes[0]) == TexDim::Cube);             // the face through a copy
    CHECK(converted(loaded(true)).tex_formats[0] == 1);
    CHECK(converted(loaded(false)).tex_formats[0] == 0);
    CHECK(TexDim(converted(loaded(true)).tex_shapes[0]) == TexDim::Tex2D);          // (its third register is the level)

    const std::string path = (std::filesystem::temp_directory_path() / "d1_shader_library_test.bin").string();
    std::filesystem::remove(path);
    const auto volume = sampled(true, false), plain = sampled(false, false);
    const GnmShader gv = program(volume), gp = program(plain);
    ShaderVariant as_volume;
    as_volume.dims[0] = TexDim::Tex3D;
    const uint64_t kv = shader_key(shader_content(gv), false, as_volume, true, 0), kp = shader_key(shader_content(gp), false, {}, true, 0);
    {
        ShaderLibrary lib;
        lib.open(path);
        {
            ShaderLibrary::Writer out(lib);
            CHECK(convert_shader(lib, out, gv, false) == 2);  // the 3D one, and the flat one that says so
            CHECK(!lib.has(kv));                             // (not before it is written)
        }
        CHECK(lib.has(kv) && !lib.has(kp));
        ShaderLibrary::Writer again(lib);
        CHECK(convert_shader(lib, again, gv, false) == 0);
    }
    {
        ShaderLibrary lib;
        lib.open(path);
        Result r;
        CHECK(lib.find(kv, r) && r.spirv == recompile(shader_desc(gv, false, as_volume, true, nullptr)).spirv);
        uint16_t slots = 0;
        CHECK(lib.slots(shader_content(gv), false, slots) && slots == 1);
        CHECK(!lib.slots(shader_content(gp), false, slots) && !lib.find(kp, r));
        // several threads, each its own writer
        std::vector<std::thread> pool;
        for (uint64_t t = 0; t < 4; ++t)
            pool.emplace_back([&, t] {
                ShaderLibrary::Writer out(lib);
                Result x;
                for (uint32_t i = 0; i < 300; ++i) {
                    x.spirv.assign(2000 + i, uint32_t(t) << 16 | i);
                    out.add(t << 32 | i | 1ull << 60, t, true, x);
                }
            });
        for (auto& t : pool) t.join();
        bool all = true;
        for (uint64_t t = 0; t < 4; ++t)
            for (uint32_t i = 0; i < 300; i += 37)
                all &= lib.find(t << 32 | i | 1ull << 60, r) && r.spirv.size() == 2000 + i && r.spirv.back() == (uint32_t(t) << 16 | i);
        CHECK(all);
        size_t read = 0;
        for (uint32_t c = 0; lib.read_chunk(c, [&](bool vs, const Result&) { read += vs; }); ++c) {}
        CHECK(read == 1200);
    }
    // held in memory: found without the file, and what is added later is found as well
    {
        ShaderLibrary lib;
        lib.open(path);
        lib.hold(), lib.hold();
        for (int i = 0; i < 5000 && lib.held() < lib.file_bytes(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CHECK(lib.held() == lib.file_bytes());
        const std::string away = path + ".away";
        std::filesystem::rename(path, away);
        Result r, x;
        CHECK(lib.find(kv, r) && r.spirv == recompile(shader_desc(gv, false, as_volume, true, nullptr)).spirv);
        std::filesystem::rename(away, path);
        const uint64_t before = lib.held();
        x.spirv.assign(500, 7);
        { ShaderLibrary::Writer out(lib); out.add(1ull << 61, 1, true, x); }
        CHECK(lib.file_bytes() > before && lib.find(1ull << 61, r) && r.spirv == x.spirv);
    }
    // a crash while writing: the last chunk is dropped, the rest stays, and the file goes on from there
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 7);
    {
        ShaderLibrary lib;
        lib.open(path);
        Result r;
        CHECK(lib.find(kv, r) && !lib.find(1ull << 61, r));
        { ShaderLibrary::Writer out(lib); CHECK(convert_shader(lib, out, gp, false) >= 1); }
        CHECK(lib.find(kp, r));
    }
    { ShaderLibrary lib; lib.open(path); Result r; CHECK(lib.find(kp, r) && lib.find(kv, r)); }
    // another build's file is started over
    if (FILE* f = std::fopen(path.c_str(), "rb+")) std::fseek(f, 14, SEEK_SET), std::fputc('?', f), std::fclose(f);
    { ShaderLibrary lib; lib.open(path); CHECK(lib.size() == 0); }
    std::filesystem::remove(path);
    std::printf(failures ? "shader library: %d failures\n" : "shader library: ok\n", failures);
    return failures != 0;
}
