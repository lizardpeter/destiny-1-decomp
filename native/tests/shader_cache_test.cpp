// The shader cache on disk: a translation survives write_result / read_result unchanged, anything
// cut short or from another format is refused, and a fetch shader ends at its s_setpc_b64 (what the
// cache key hashes; the bytes after it are padding that differs between runs).
#include <cstdio>
#include <cstring>
#include <vector>

#include "gcn.h"
#include "recompile.h"

using namespace d1::gcn;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    Result r;
    r.spirv = {0x07230203u, 0x00010300u, 1, 2, 3, 0xDEADBEEFu};
    r.bindings = {{Binding::Texture, 3, 7}, {Binding::ConstBuffer, 1, 13}};
    r.attribs = {{2, 1, 12, 0x0D, 7, 3, 4, 0}};
    r.tex_mask = 0x8009, r.samp_mask = 0x0003, r.cb_mask = 0x0102, r.param_exports = 0x1F, r.ps_inputs = 0xF0;
    r.ps_flat_inputs = 0x10, r.color_outputs = 0x3;
    r.writes_depth = true, r.discards = false, r.uses_branches = true, r.reads_matrices = true;
    r.sampler_textures[0] = 0x1, r.sampler_textures[15] = 0x8000;
    r.own_pixel_mask = 0x0005, r.own_pixel[2] = {1, 3, {14, 15}};
    r.problems = {"first", "", "third problem"};

    const std::vector<uint8_t> b = write_result(r);
    Result o;
    CHECK(read_result(b.data(), b.size(), o));
    CHECK(o.spirv == r.spirv);
    CHECK(o.bindings.size() == 2 && o.bindings[1].kind == Binding::ConstBuffer && o.bindings[1].api_slot == 1 &&
          o.bindings[1].binding == 13);
    CHECK(o.attribs.size() == 1 && std::memcmp(&o.attribs[0], &r.attribs[0], sizeof(VertexAttrib)) == 0);
    CHECK(o.tex_mask == r.tex_mask && o.samp_mask == r.samp_mask && o.cb_mask == r.cb_mask);
    CHECK(o.param_exports == r.param_exports && o.ps_inputs == r.ps_inputs && o.ps_flat_inputs == r.ps_flat_inputs);
    CHECK(o.color_outputs == r.color_outputs);
    CHECK(o.writes_depth && !o.discards && o.uses_branches && o.reads_matrices);
    CHECK(std::memcmp(o.sampler_textures, r.sampler_textures, sizeof r.sampler_textures) == 0);
    CHECK(o.own_pixel_mask == r.own_pixel_mask && std::memcmp(o.own_pixel, r.own_pixel, sizeof r.own_pixel) == 0);
    CHECK(o.problems == r.problems);

    // every shorter prefix is refused, and so is a trailing byte
    for (size_t n = 0; n < b.size(); ++n) {
        Result t;
        if (read_result(b.data(), n, t)) { CHECK(!"a prefix was accepted"); break; }
    }
    std::vector<uint8_t> longer = b;
    longer.push_back(0);
    CHECK(!read_result(longer.data(), longer.size(), o));
    std::vector<uint8_t> other = b;
    other[0] ^= 0x40;  // another format version
    CHECK(!read_result(other.data(), other.size(), o));

    // A fetch shader from the game (VS with five vertex buffers): 17 instructions ending in
    // s_setpc_b64 s[0:1], then the padding the size field also counts.
    const uint32_t fetch[] = {0xc0880304, 0xc08a0308, 0xc08c030c, 0xc08e0310, 0xc0900314, 0xbf8c007f, 0xe00c2000,
                              0x80040403, 0xe00c2000, 0x80050803, 0xe00c2000, 0x80060c03, 0xe00c2000, 0x80071003,
                              0xe00c2000, 0x80081403, 0xbf8c0000, 0xbe802000, 0x00000005, 0xab1c1f22, 0xab2d2a31};
    const Program p = decode(reinterpret_cast<const uint8_t*>(fetch), sizeof fetch);
    CHECK(p.ended);
    CHECK(!p.insts.empty() && p.insts.back().pc + p.insts.back().size == 18 * 4);

    std::printf("%s\n", failures ? "shader cache: FAILED" : "shader cache: ok");
    return failures ? 1 : 0;
}
