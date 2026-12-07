// Unlock flags, counters and expressions. The file path is a proposal (docs/source-tree.md); the names are made
// up (records/names.tsv).
#include "spasaha/investment/unlock.h"

namespace d1::spasaha {

D1_GAME_ABI bool unlock_flag_set(const uint8_t* flags, uint32_t index_register) {
    const uint16_t index = uint16_t(index_register);
    if (index > 0x1fff) return false;
    return flags[index] == 2;
}
D1_FAITHFUL(0028cfe0, unlock_flag_set);

D1_GAME_ABI int32_t unlock_counter_value(const int32_t* counters, uint32_t index_register) {
    const uint16_t index = uint16_t(index_register);
    if (index > 0x7ff) return 0;
    return counters[index];
}
D1_FAITHFUL(0028d160, unlock_counter_value);

// unlock_expression_value (0028e590). A stack of 64 values; pushing a 65th, a binary operator with fewer than
// two values, or reaching the end leaves the result: the only value if exactly one is on the stack, else 0. An
// unknown opcode (with two values or more), not or negate on an empty stack, and division or remainder by 0
// give 0. B0203: INT32_MIN / -1 and INT32_MIN % -1 trap (idiv).
D1_GAME_ABI int32_t unlock_expression_value(const UnlockState* state, const UnlockExpression* expression) {
    if (int32_t(expression->count) == 0 || expression->count <= 0) return 0;
    int32_t stack[64];
    int32_t top = -1;
    for (int64_t i = 0; i < expression->count; ++i) {
        const UnlockOp& op = expression->data()[i];
        const int32_t code = op.opcode;
        if (code == 1) {
            if (top > 62) {
                ++top;
                break;
            }
            stack[top + 1] = game_function<decltype(unlock_flag_set)>(kUnlockFlagSet)(state->flags, op.operand);
            ++top;
            continue;
        }
        if (code == 0x0a) {
            if (top > 62) {
                ++top;
                break;
            }
            stack[top + 1] =
                game_function<decltype(unlock_counter_value)>(kUnlockCounterValue)(state->counters, op.operand);
            ++top;
            continue;
        }
        if (code == 0x0b) {
            if (top > 62) {
                ++top;
                break;
            }
            stack[++top] = op.operand;
            continue;
        }
        if (code == 2) {
            if (top < 0) return 0;
            stack[top] = stack[top] == 0;
            continue;
        }
        if (code == 0x15) {
            if (top < 0) return 0;
            stack[top] = int32_t(0u - uint32_t(stack[top]));
            continue;
        }
        if (top <= 0) break;
        const int32_t a = stack[top - 1];
        const int32_t b = stack[top];
        int32_t value;
        switch (code) {
        case 3: value = a != 0 || b != 0; break;
        case 4: value = a != 0 && b != 0; break;
        case 5: value = !(a != 0 || b != 0); break;
        case 6:
        case 9: value = a != b; break;
        case 7: value = !(a != 0 && b != 0); break;
        case 8: value = a == b; break;
        case 0x0c: value = a > b; break;
        case 0x0d: value = a >= b; break;
        case 0x0e: value = a < b; break;
        case 0x0f: value = a <= b; break;
        case 0x10: value = int32_t(uint32_t(a) + uint32_t(b)); break;
        case 0x11: value = int32_t(uint32_t(a) - uint32_t(b)); break;
        case 0x12: value = int32_t(uint32_t(a) * uint32_t(b)); break;
        case 0x13:
            if (b == 0) return 0;
            value = a / b;
            break;
        case 0x14:
            if (b == 0) return 0;
            value = a % b;
            break;
        default: return 0;
        }
        stack[top - 1] = value;
        --top;
    }
    return top == 0 ? stack[0] : 0;
}
D1_FAITHFUL(0028e590, unlock_expression_value);

D1_GAME_ABI bool unlock_expression_holds_in(const UnlockState* state, const UnlockExpression* expression) {
    return game_function<decltype(unlock_expression_value)>(0x0028e590)(state, expression) != 0;
}
D1_FAITHFUL(0028e560, unlock_expression_holds_in);

D1_GAME_ABI bool unlock_expression_holds(void* context, const UnlockExpression* expression) {
    uint8_t* profile = game_function<D1_GAME_ABI uint8_t*(void*)>(kContextProfile)(context);
    return game_function<decltype(unlock_expression_value)>(0x0028e590)(
               reinterpret_cast<const UnlockState*>(profile + kProfileUnlockState), expression) != 0;
}
D1_FAITHFUL(0028e530, unlock_expression_holds);

D1_GAME_ABI int32_t unlock_expression_value_of(void* context, const UnlockExpression* expression) {
    uint8_t* profile = game_function<D1_GAME_ABI uint8_t*(void*)>(kContextProfile)(context);
    return game_function<decltype(unlock_expression_value)>(0x0028e590)(
        reinterpret_cast<const UnlockState*>(profile + kProfileUnlockState), expression);
}
D1_FAITHFUL(0028e570, unlock_expression_value_of);

D1_GAME_ABI bool unlock_expression_present(const UnlockExpression* expression) {
    return expression != nullptr && int32_t(expression->count) != 0;
}
D1_FAITHFUL(0028eba0, unlock_expression_present);

}  // namespace d1::spasaha
