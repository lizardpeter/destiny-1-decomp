// The probe for verify_investment_progression.py: exports the reconstruction
// (spasaha/investment/investment_progression.cpp) to the test. The functions it covers call nothing.
#include <cstdint>

#include "spasaha/investment/progression.h"

extern "C" uint64_t probe_walk_steps() { return uint64_t(&d1::spasaha::progression_walk_steps); }
