// The native backend's render-target fills (gfx/backend/render_targets.h): each fill names the image
// it made, and fill references (engine fields, block pointers) name that image afterwards, also after
// the record has been filled again.
#include "backend/render_targets.h"

#include <cstdio>
#include <cstdlib>

using namespace d1::nb;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    alignas(16) static unsigned char table[kRecords * kRecordBytes];
    const uint64_t r0 = reinterpret_cast<uint64_t>(table);
    CHECK(block_fill_ref(table + kColourBlock) == kNoFill);  // (no table placed yet)
    place_records(r0);
    CHECK(records() == r0);

    // a fill, its image, its reference
    const uint32_t f1 = begin_fill(7);
    CHECK(f1 != 0 && current_fill(7) == f1);
    CHECK(image(7, f1) == 0);  // (nothing made yet)
    set_image(7, f1, 0x1000);
    const uint32_t ref1 = fill_ref(7);
    CHECK(ref1 == (f1 << 8 | 7));
    CHECK(image_of(ref1) == 0x1000);
    CHECK(block_fill_ref(table + 7 * kRecordBytes + kColourBlock) == ref1);
    CHECK(block_fill_ref(table + 7 * kRecordBytes + kColourBlock + 4) == kNoFill);  // (not a block)
    CHECK(block_fill_ref(table + kRecords * kRecordBytes + kColourBlock) == kNoFill);

    // the record filled again: the old reference keeps its image
    const uint32_t f2 = begin_fill(7);
    CHECK(f2 != f1);
    set_image(7, f2, 0x2002);
    CHECK(image_of(ref1) == 0x1000);
    CHECK(image_of(fill_ref(7)) == 0x2002);

    // engine field values: plain ids, 0 and a display buffer's 1 name no fill
    CHECK(fill_ref_of(0) == kNoFill && fill_ref_of(1) == kNoFill && fill_ref_of(0x5F) == kNoFill);
    CHECK(fill_ref_of(ref1) == ref1);
    CHECK(fill_ref_of(0x160) == kNoFill);  // (id 0x60: out of range)
    CHECK(fill_ref(0) == kNoFill && fill_ref(kRecords) == kNoFill);
    CHECK(image_of(kNoFill) == 0);

    // the fill number wraps, and a reused number starts with no image
    for (uint32_t i = 0; i < kFills; ++i) begin_fill(7);
    CHECK(current_fill(7) == f2);
    CHECK(image(7, f2) == 0);

    set_format(3, 0x00fac00a);
    CHECK(format(3) == 0x00fac00a && format(kRecords) == 0);

    if (failures) return 1;
    std::printf("render targets: all checks passed\n");
    return 0;
}
