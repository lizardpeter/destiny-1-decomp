// Unlock state and unlock expressions: the profile's unlock flags and counters, and the small stack
// machine definitions use to test them (policies, grant counters, rewards).
// Names are made up (records/names.tsv); layouts at the original offsets.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "spasaha/investment/progression.h"

namespace d1::spasaha {

// One instruction (8 bytes). Opcodes (0028e590): 1 push flag, 0x0a push counter, 0x0b push the operand,
// 2 not, 0x15 negate; binary on the top two: 3 or, 4 and, 5 nor, 6 and 9 not equal, 7 nand, 8 equal,
// 0x0c >, 0x0d >=, 0x0e <, 0x0f <=, 0x10 +, 0x11 -, 0x12 *, 0x13 /, 0x14 %.
struct UnlockOp {
    int8_t opcode;          // +0x00
    uint8_t unknown_01[3];
    int32_t operand;        // +0x04
};
static_assert(sizeof(UnlockOp) == 8);
using UnlockExpression = TagArray<UnlockOp>;

// The unlock state (profile +4): flag bytes (2 = set) and counters.
struct UnlockState {
    uint8_t flags[0x2000];      // +0x0000
    int32_t counters[0x800];    // +0x2000
};
static_assert(sizeof(UnlockState) == 0x4000);
constexpr int kProfileUnlockState = 4;

constexpr uint64_t kUnlockFlagSet = 0x0028cfe0;
constexpr uint64_t kUnlockCounterValue = 0x0028d160;

// 0028cfe0: whether flag i (the i16 of the register, unsigned) is set; past 0x1fff: no.
D1_GAME_ABI bool unlock_flag_set(const uint8_t* flags, uint32_t index_register);
// 0028d160: counter i (the i16 of the register, unsigned); past 0x7ff: 0.
D1_GAME_ABI int32_t unlock_counter_value(const int32_t* counters, uint32_t index_register);
// 0028e590: the expression's value (0 when it is empty or malformed).
D1_GAME_ABI int32_t unlock_expression_value(const UnlockState* state, const UnlockExpression* expression);
// 0028e560: value != 0.
D1_GAME_ABI bool unlock_expression_holds_in(const UnlockState* state, const UnlockExpression* expression);
// 0028e530: value != 0 in the context's profile.
D1_GAME_ABI bool unlock_expression_holds(void* context, const UnlockExpression* expression);
// 0028e570: the value in the context's profile.
D1_GAME_ABI int32_t unlock_expression_value_of(void* context, const UnlockExpression* expression);
// 0028eba0: whether there is an expression (non-null, count's low 32 bits nonzero).
D1_GAME_ABI bool unlock_expression_present(const UnlockExpression* expression);

}  // namespace d1::spasaha
