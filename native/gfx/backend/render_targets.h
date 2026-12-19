// The native backend's render targets: which image each fill of the engine's render-target records
// made (engine/gfx/render_target_records.h). A record is filled by the engine (00819f20, then its
// T# by 0081a330); each target fill is a new fill, and the engine's copies of the record (the target
// set 0081b130 builds, the device's and saved state's record ids, the T# copies) name the fill they
// were made from, as fill << 8 | id (a "fill reference"). Images are opaque here (the renderer's
// handles, bit 1: the T# reads the stencil plane). Lock-free reads; writes under the caller's lock.
#pragma once
#include <cstdint>

namespace d1::nb {

constexpr uint32_t kRecords = 0x60;   // (0081a650 initialises 96 records)
constexpr uint32_t kFills = 0x1000;   // fills remembered per record
constexpr uint32_t kNoFill = ~0u;
constexpr uint64_t kRecordBytes = 0xE0, kColourBlock = 0x88;

// The engine's record table (record 0's address), once the first fill has placed it.
void place_records(uint64_t record0);
uint64_t records();

// The fill a record's fill call is: a target fill (00819f20) always a new one, the T# fill after it
// (0081a330) the current one when that made the same image (bits 0-1 ignored), else a new one.
uint32_t fill_for(uint32_t id, uintptr_t image, bool target_fill);
// A new fill of record id; the current one; the image a fill made (0: none yet).
uint32_t begin_fill(uint32_t id);
uint32_t current_fill(uint32_t id);  // (fill number)
void set_image(uint32_t id, uint32_t fill, uintptr_t image);
uintptr_t image(uint32_t id, uint32_t fill);
// How a fill's T# reads its image, converted once at the fill (render_target_view_of): the channel
// selection (bits 0-11), base level (12-15), dimension type (16-19) and number format (20-23).
uint32_t view_of_tsharp(const uint32_t* tsharp);
void set_view(uint32_t id, uint32_t fill, uint32_t view);
uint32_t view(uint32_t id, uint32_t fill);
// The bindless view a fill is sampled through, made when the fill got its view (0: none yet): the
// view id (bits 0-15), gcn::TexDim (16-17), kind (18-19: float, uint, sint), filterable (20).
void set_sampled(uint32_t id, uint32_t fill, uint32_t sampled);
uint32_t sampled(uint32_t id, uint32_t fill);
inline uint32_t view_select(uint32_t v) { return v & 0xFFF; }
inline uint32_t view_base_level(uint32_t v) { return v >> 12 & 0xF; }
inline uint32_t view_type(uint32_t v) { return v >> 16 & 0xF; }
inline uint32_t view_nfmt(uint32_t v) { return v >> 20 & 0xF; }

// Fill references: the current one of record id (kNoFill for id 0 or out of range), the one a
// record's colour block (by its place in the table) names now, a value from an engine field (a
// plain id, 0 or a display buffer's 1: kNoFill), and the image one names (0: none).
uint32_t fill_ref(uint32_t id);
// The slice a record's colour target renders now (kept by the engine's own calls): 0 every slice (each
// target fill), else slice + 1 (render_target_select_slice, 0081a2a0). A colour binding's reference
// carries it in bits kSliceShift.. (0081b130 hands the device fill << 8 | id | slice << kSliceShift).
constexpr uint32_t kSliceShift = 20;
void set_slice(uint32_t id, uint32_t code);
uint32_t slice(uint32_t id);
inline uint32_t binding_slice(uint32_t ref) { return ref >> kSliceShift; }
uint32_t block_fill_ref(const void* colour_block);
inline uint32_t fill_ref_of(uint32_t v) { return v >= 0x100 && (v & 0xFF) < kRecords ? v : kNoFill; }
uintptr_t image_of(uint32_t ref);

// The targets each engine device renders to, as its setters named them (fill references; kNoFill:
// none named, a display buffer, or a depth target known only by its block). kDevices: the engine's five.
constexpr int kDevices = 16;
void set_device_targets(int device, const uint32_t* colour_fields, uint32_t depth_field);  // (engine field values)
uint32_t device_colour(int device, int slot);
uint32_t device_depth(int device);
// Changes whenever a fill's image is set (what a fill reference resolves to may have changed).
uint64_t generation();

// The format code each record's target fill took (a Gnm DataFormat; the enhanced 00819f20 hands it over).
void set_format(uint32_t id, uint32_t code);
uint32_t format(uint32_t id);

}  // namespace d1::nb
