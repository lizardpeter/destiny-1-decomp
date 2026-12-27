#include "backend/buffer_binding.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using namespace d1::ng;
static void check(bool b) { if (!b) std::abort(); }
int main() {
    for (uint32_t f = 0; f < 1u << 20; ++f) {
        const VertexFormat v = vertex_format(f);
        check(v.nfmt == (f / 256) % 8);
        check(v.dfmt == (((f % 256) > 0 && (f % 256) < 15 && ((f / 2048) % 2) == 0) ? f % 16 : 0));
    }
    std::puts("1048576 vertex format words passed");
}
