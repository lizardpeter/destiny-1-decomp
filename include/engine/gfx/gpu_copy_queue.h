// The engine's memory copy queue ("GPU Blitter Ring Buffer", 007daa60): a ring of 0xa00 0x40-byte records at
// *026df268 (cursor at +0x28000: tail << 32 | head). A producer reserves a record, fills it (dst +0x08, src +0x10,
// bytes +0x18, completion +0x20 with its two values +0x28 / +0x30) and marks it ready (+0x00 = 1); the consumer
// issues ready records (+0x3c: 0 waiting, 1 issued with its batch's sequence at +0x38, 2 done) and, once the
// completion label (*026df288) has reached a record's sequence, calls its completion and frees it. Names made up
// except where records/names.tsv says otherwise.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

using CopyDone = D1_GAME_ABI void(const uint64_t*, const uint64_t*, uint64_t, uint64_t);

// 007da960: queue a copy of bytes from src to dst (record: one reserved already, or 0 to reserve one); false when
// the ring is full.
D1_GAME_ABI bool gpu_copy_queue_reserve_entry(uint64_t dst, uint64_t src, uint32_t bytes, CopyDone* done,
                                              const uint64_t* a, const uint64_t* b, uint8_t* record);
// 007db230: the completion label, one 4-byte GPU allocation (000b49b0 type 0xe) holding the last sequence - 1.
D1_GAME_ABI void gpu_copy_queue_label_init();

}  // namespace d1::engine::gfx
