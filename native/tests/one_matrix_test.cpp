// Which vertex programs can draw several objects at once, each with its matrix by the instance's number
// (gcn::Result::reads_matrices), on hand-encoded GCN programs: only those that read the matrix at known places and
// look at the instance's number (v3 at the start, vertex inputs that go by it) in no other way.
#include <cstdio>
#include <vector>

#include "gcn.h"
#include "recompile.h"

using namespace d1::gcn;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {
using Code = std::vector<uint32_t>;
// encodings (gfx7)
uint32_t smrd(uint32_t op, uint32_t sdst, uint32_t sbase, uint32_t off, bool imm = true) { return 0x18u << 27 | op << 22 | sdst << 15 | (sbase / 2) << 9 | uint32_t(imm) << 8 | off; }
uint32_t matrix(uint32_t off) { return smrd(10, 20, 4, off); }  // s_buffer_load_dwordx4 s[20:23] from slot 11
uint32_t sop1(uint32_t op, uint32_t sdst, uint32_t src) { return 0x17Du << 23 | sdst << 16 | op << 8 | src; }
uint32_t mul(uint32_t vdst, uint32_t src0, uint32_t vsrc1) { return 8u << 25 | vdst << 17 | vsrc1 << 9 | src0; }
uint32_t mov(uint32_t vdst, uint32_t src0) { return 0x3Fu << 25 | vdst << 17 | 1u << 9 | src0; }
constexpr uint32_t kSwapPc = 0x21, kSetPc = 0x20, kMov64 = 4, kExec = 126, kAll = 193, kEnd = 0x17Fu << 23 | 1u << 16;

Code fetch(uint32_t index) {  // v[4:6] from stream 0, by the vertex's or the instance's number
    return {smrd(2, 16, 2, 0), 0x38u << 26 | 2u << 18 | 1u << 13, index | 4u << 8 | 4u << 16 | 128u << 24, sop1(kSetPc, 0, 0)};
}
bool together(const Code& body, const Code& f = fetch(0), uint8_t slot = 11) {
    Code c{sop1(kSwapPc, 0, 0)};
    c.insert(c.end(), body.begin(), body.end());
    c.push_back(0x3Eu << 26 | 0xFu | 12u << 4 | 1u << 11), c.push_back(4u | 5u << 8 | 6u << 16 | 7u << 24);  // (the position)
    c.push_back(kEnd);
    ShaderDesc d;
    d.stage = Stage::Vertex;
    d.code = reinterpret_cast<const uint8_t*>(c.data()), d.code_size = uint32_t(c.size() * 4);
    d.fetch = reinterpret_cast<const uint8_t*>(f.data()), d.fetch_size = uint32_t(f.size() * 4);
    d.slots = {{kUsageSubPtrFetchShader, 0, 0, 0}, {kUsagePtrVertexBufferTable, 0, 2, 0}, {kUsageImmConstBuffer, slot, 4, 0}, {kUsageImmConstBuffer, 12, 8, 0}};
    d.user_sgprs = 12;
    const Result r = recompile(d);
    for (const auto& p : r.problems) std::printf("problem: %s\n", p.c_str()), ++failures;
    Result o;
    const auto bytes = write_result(r);
    CHECK(read_result(bytes.data(), bytes.size(), o) && o.reads_matrices == r.reads_matrices);
    return r.reads_matrices;
}
}  // namespace

int main() {
    const uint32_t use = mul(4, 20, 4), v3 = 256 + 3, other = smrd(10, 20, 8, 0);
    CHECK(together({matrix(0), use}));
    CHECK(together({matrix(0), matrix(12), use}));       // (its last row)
    CHECK(!together({matrix(0), matrix(13), use}));      // past the matrix: more than one thing is in there
    CHECK(!together({smrd(10, 20, 4, 9, false), use}));  // at a place worked out while it runs
    CHECK(!together({other, use}));                      // no matrix read
    CHECK(!together({matrix(0), use}, fetch(0), 10));    // another slot
    CHECK(!together({matrix(0), use}, fetch(3)));        // an input of each instance's own
    CHECK(!together({matrix(0), mul(4, 20, 3)}));        // the number itself
    CHECK(together({matrix(0), mov(3, 20), mul(4, v3, 4)}));                                     // v3 holds something else by then
    CHECK(!together({matrix(0), sop1(kMov64, kExec, 20), mov(3, 20), sop1(kMov64, kExec, kAll), mul(4, v3, 4)}));  // ... in some lanes
    std::printf("programs that draw several objects at once: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
