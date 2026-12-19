// A tag's object storage (names made up, records/names.tsv).
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// tag_object_free (000cd9e0): a tag's object storage freed, three frames after the tag's release (000cefa0)
// or when its creation fails (000cdf40): into the small-object container whose range holds it (four, at
// 0254edd0: each the container's address, then its container index at +8), else back to the large-object
// heap (0254edc0), whose bytes are taken off the counter of the tag's memory class (header bits 16-23).
// `header` is the tag's header word: its type in bits 24-31.
D1_GAME_ABI void tag_object_free(uint64_t object, uint32_t header);

}  // namespace d1::engine
