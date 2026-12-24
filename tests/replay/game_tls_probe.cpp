// The probe for verify_game_tls.py: the loader's own game_tls.cpp on the mapped executable.
#include "game_tls.h"

#include "d1/image.h"

extern "C" {
const char* probe_bind(uint8_t* image, uint32_t text_bytes) {
    const char* why = nullptr;
    return d1::game_tls_bind(image, image, image + text_bytes, &why) ? "" : why;
}
uint32_t probe_slot(uint32_t i) { return i < d1::kGameTlsSlotCount ? d1::kGameTlsSlots[i].at : 0; }
void* probe_thread_pointer() { return d1::guest_thread_pointer(); }
}
