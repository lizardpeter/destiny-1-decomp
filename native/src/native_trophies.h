// The player's trophies (P0097): data/trophies/<account>.txt, a line for each one earned.
#pragma once
#include <cstdint>

namespace d1 {
// A bit for each trophy earned (128).
void native_trophies_earned(uint32_t (&earned)[4]);
// Earns a trophy: saved, and shown. platinum: the platinum trophy's number if this one completed it (earned too then),
// else -1. False: there is no such trophy. Earning one again changes nothing.
bool native_trophy_unlock(int32_t trophy, int32_t& platinum);
}  // namespace d1
