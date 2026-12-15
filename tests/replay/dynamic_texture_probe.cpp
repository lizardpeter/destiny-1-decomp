// The probe for verify_dynamic_texture.py: the reconstruction (engine/gfx/dynamic_texture.cpp); the table is the
// image's own (026f2398), patterned by the test.
#include <cstdint>

#include "engine/gfx/dynamic_texture.h"

extern "C" {
void recon_unlock(uint64_t index) { d1::engine::gfx::dynamic_texture_unlock(index); }
void recon_record_unlock(uint64_t record) {
    d1::engine::gfx::dynamic_texture_record_unlock(reinterpret_cast<d1::engine::gfx::DynamicTexture*>(record));
}
}
