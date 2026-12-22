// control_program_run (00744990): one frame of the local player's control through its control program
// (include/omaha/player_control/control_program.h). Verified by tests/replay/verify_control_program.py. The file
// path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "omaha/player_control/control_program.h"

#include <cmath>
#include <cstring>

#include "engine/tag/tag_handle.h"

namespace d1::omaha {
namespace {
using engine::InputAbstractButton;
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }

// The objects (index & 0x1fff): base at 026897f8, stride at 02689800, the header mask at 02689818.
const uint8_t* object_data(int32_t object) {
    const uint8_t* base = image_global<const uint8_t*>(0x026897f8);
    const uint32_t off = uint32_t(object & 0x1fff) * image_global<uint32_t>(0x02689800);
    const uint64_t mask = uint64_t(int64_t(image_global<int32_t>(0x02689818)));
    uint64_t header;
    std::memcpy(&header, base + off + 8, 8);
    return reinterpret_cast<const uint8_t*>(uint64_t(base) + off - (mask & header));
}
template <class T>
T field(const uint8_t* p, uint64_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
const uint8_t* unit_body(int32_t unit) { return object_data(field<int32_t>(object_data(unit), 0x68)); }

int32_t slot_unit(int32_t slot) { return call<D1_GAME_ABI int32_t(int32_t)>(0x00923110)(slot); }
uint8_t* slot_control(int32_t slot) { return call<D1_GAME_ABI uint8_t*(int32_t)>(0x0091ab30)(slot); }
engine::InputAbstractionPlayer* slot_input(uint32_t player) {
    return call<D1_GAME_ABI engine::InputAbstractionPlayer*(uint32_t)>(0x00928560)(player);
}
void clear_event(ControlEvent* e) { call<D1_GAME_ABI void(ControlEvent*)>(0x00914540)(e); }
void clear_target(void* target) { call<D1_GAME_ABI void(void*)>(0x0062a590)(target); }
uint8_t* program_data(const ControlProgramSlot& s) {
    return const_cast<uint8_t*>(tag_data(s.tag)) + s.block;
}

// The event while the input is held: the player's own state repeated (its facing, weapon and flags).
void hold_event(ControlEvent* e, int32_t unit, int32_t slot) {
    const uint8_t* body = unit_body(unit);
    const uint32_t id = call<D1_GAME_ABI uint32_t(int32_t)>(0x00913f50)(unit);
    const uint8_t* players = field<const uint8_t*>(image_global<const uint8_t*>(0x0273ea80), 8);
    std::memcpy(e->facing, slot_control(slot) + 0x18, sizeof e->facing);
    const uint8_t* player = players + uint64_t(uint16_t(id)) * 0x2af0;
    e->flags = field<uint32_t>(body, 0x9e4) & 1 ? e->flags | 1u : e->flags & ~1u;
    e->unknown_00[0] = player[0x2930];
    e->unknown_00[1] = player[0x2931];
    std::memcpy(&e->weapon_set, player + 0x29ac, 8);  // (and weapon)
    e->only_move = player[0x296a];
}

// The wanted weapon, before the program: read again when the unit's weapons changed, and never left at 3 when the
// unit isn't on it. Whether the unit's state keeps the strafe counter at 0 (00bd1c50).
bool refresh_weapon(ControlProgramSlot& s, int32_t unit) {
    const uint8_t* body = unit_body(unit);
    const int32_t set = s.weapon_set;
    if (set != call<D1_GAME_ABI int32_t(int32_t)>(0x00bd5bf0)(unit))
        call<D1_GAME_ABI void(int32_t, int32_t*)>(0x00bd5b80)(unit, &s.weapon_set);
    const bool still = call<D1_GAME_ABI uint8_t(const uint8_t*)>(0x00bd1c50)(body + 0x9d0);
    struct {
        alignas(8) uint8_t inventory[0x28];
        uint8_t valid;
    } q;
    q.valid = 0;
    if (call<D1_GAME_ABI uint8_t(int32_t, void*)>(0x00bd51e0)(unit, &q) && s.weapon == 3 &&
        call<D1_GAME_ABI int32_t(void*)>(0x00354cf0)(&q) != 3)
        s.weapon = call<D1_GAME_ABI int32_t(void*)>(0x003554c0)(&q);
    return still;
}

// The record's zoom level (+0x4e) from the unit's weapon, -1 when it can't zoom now.
void refresh_zoom(uint8_t* control, int32_t unit) {
    const uint8_t* part = call<D1_GAME_ABI const uint8_t*(int32_t, int32_t)>(0x00bcf4a0)(unit, 3);
    // (B0230: a unit without the part would be read through a null pointer)
    const uint8_t* state = part ? object_data(field<int32_t>(part, 0x18)) + 0x9d0 : nullptr;
    const int32_t weapon = call<D1_GAME_ABI int32_t(int32_t)>(0x00bd3540)(unit);
    int16_t zoom = -1;
    std::memcpy(control + 0x4e, &zoom, 2);
    const int8_t level = int8_t(state[1]);
    if (level == -1) return;
    if (!call<D1_GAME_ABI uint8_t(const uint8_t*)>(0x00bd1b80)(unit_body(unit))) return;
    if (weapon != -1 && !call<D1_GAME_ABI uint8_t(int32_t)>(0x00bc9790)(weapon)) return;
    zoom = level;
    std::memcpy(control + 0x4e, &zoom, 2);
}

// How many frames the player has strafed with the look still and no aim friction (+0xcc, and +0xc8 at the limit).
void count_strafe(uint8_t* control, const UnitAction& a, const engine::InputAbstractionPlayer& in, bool counts) {
    int32_t n = 0;
    uint8_t full = 0;
    if (counts && !control[0x140] && std::fabs(a.value[0]) > 0.5f && in.axes[4] == 0.0f && in.axes[5] == 0.0f) {
        const int32_t limit = field<int32_t>(call<D1_GAME_ABI const uint8_t*()>(0x00526f80)(), 0x1d8);
        std::memcpy(&n, control + 0xcc, 4);
        n = n < 0 ? 0 : int32_t(uint32_t(n) + 1);
        if (n > limit) n = limit;
        full = n == limit;
    }
    std::memcpy(control + 0xcc, &n, 4);
    control[0xc8] = full;
}

// The program's input for this frame, and the look it needs run first.
void read_input(float dt, float f2, int32_t slot, uint32_t player, ControlProgramSlot& s, uint8_t* control, bool still,
                ControlProgramInput& out) {
    engine::InputAbstractionPlayer* in = slot_input(player);
    alignas(16) uint8_t settings[0xa8];
    call<D1_GAME_ABI void(void*, uint32_t)>(0x00928520)(settings, player);
    UnitAction a;
    std::memset(&a, 0, sizeof a);
    clear_target(a.target);
    a.target_id = -1;
    const int32_t unit = slot_unit(slot);
    if (unit != -1) refresh_zoom(control, unit);
    call<D1_GAME_ABI void(float, float, int32_t, uint32_t, engine::InputAbstractionPlayer*, uint8_t*, UnitAction*)>(0x0091b500)(
        dt, f2, slot, player, in, control, &a);
    if (!call<D1_GAME_ABI uint8_t(int32_t)>(0x008e3ae0)(slot))
        call<D1_GAME_ABI void(float, float, float, float, int32_t, UnitAction*)>(0x00920b90)(
            a.value[5], a.value[6], dt, f2, slot, &a);
    count_strafe(control, a, *in, settings[0x9a] != 0 && !still);
    out.move[0] = in->axes[0], out.move[1] = in->axes[1];
    out.look[0] = in->axes[3], out.look[1] = in->axes[5];
    std::memcpy(out.facing, control + 0x18, 12);
    std::memcpy(out.unknown_30, control + 0x24, 12);
    for (int i = 0; i < engine::kInputAbstractButtons; ++i) {
        const InputAbstractButton& b = in->buttons[i];
        const bool usable = !(b.flags & 1) && (b.unknown_10 == engine::kInputNoBinding || b.unknown_10 == b.unknown_0c);
        out.button[i] = usable ? b.analog : 0.0f;
    }
    std::memcpy(s.target, a.target, sizeof s.target);
    s.target_id = a.target_id;
}

// Whether something holds the input: the interface, a mode, a screen (all asked, as the original does).
bool input_held(int32_t slot) {
    const int32_t mode = call<D1_GAME_ABI int32_t()>(0x0010c430)();
    const uint8_t menu = call<D1_GAME_ABI uint8_t(int32_t)>(0x008e3b10)(slot);
    const uint8_t loading = call<D1_GAME_ABI uint8_t()>(0x001dad30)();
    const uint8_t development = call<D1_GAME_ABI uint8_t()>(0x000014d0)();
    void* screen = call<D1_GAME_ABI void*()>(0x00958d30)();
    const int32_t id = call<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(slot);
    const int32_t player = call<D1_GAME_ABI int32_t(int32_t)>(0x009231e0)(id);
    const uint8_t on_screen = call<D1_GAME_ABI uint8_t(void*, int32_t)>(0x00959fc0)(screen, player);
    return menu || loading || development || mode == 7 || mode == 9 || on_screen;
}

// The program's part. False when no program ran (none for the slot, or an empty one): the event is held.
bool run_program(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event, WeaponChoice choice) {
    if (control_programs()->loaded == -1) return false;
    ControlProgramSlot& s = control_programs()->slot[slot];
    if (s.tag == -1) {
        call<D1_GAME_ABI void(int32_t)>(0x00744850)(slot);
        if (s.tag == -1) return false;
    }
    ControlProgramInput input;
    std::memset(&input, 0, sizeof input);
    ControlEvent out;
    call<D1_GAME_ABI void(ControlEvent*)>(0x0073d590)(&out);
    uint8_t* program = program_data(s);
    const int32_t unit = slot_unit(slot);
    uint8_t* control = slot_control(slot);
    std::memcpy(program + 0x88, &dt, 4);
    std::memcpy(program + 0x8c, &f2, 4);
    const int32_t zero = 0, runs = int32_t(field<uint32_t>(program, 0x80) + 1);
    std::memcpy(program + 0x84, &zero, 4);
    std::memcpy(program + 0x80, &runs, 4);
    clear_target(s.target);
    const bool still = unit != -1 && refresh_weapon(s, unit);
    if (player <= 3) read_input(dt, f2, slot, player, s, control, still, input);

    ControlProgramSlot& now = control_programs()->slot[slot];
    program = program_data(now);
    const int32_t code = field<int32_t>(program, 0x20);
    const bool ran = code != 0 && code != -1 && field<int32_t>(program, 0x28) != -1;
    if (ran)
        call<D1_GAME_ABI void(uint8_t*, const ControlProgramInput*, ControlEvent*)>(0x00353510)(program + 0x20, &input, &out);
    ControlProgramSlot& after = control_programs()->slot[slot];
    const int32_t unit_after = slot_unit(slot);
    if (choice && ran && unit_after != -1) choice(unit_after, after.weapon);  // P0082 (none in the faithful build)
    std::memcpy(static_cast<void*>(event), &out, 0xdc);
    std::memcpy(event->target, after.target, sizeof event->target);
    alignas(8) uint8_t reference[0x10];
    call<D1_GAME_ABI void(void*, int32_t)>(0x00072050)(reference, after.target_id);
    std::memcpy(&event->target_ref, reference, 8);
    event->weapon_set = after.weapon_set, event->weapon = after.weapon;
    if (unit_after != -1 && !call<D1_GAME_ABI uint8_t()>(0x005c4590)()) {
        const int32_t weapon = event->weapon;
        if (weapon == -1 || call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x00bd5340)(unit_after, int16_t(weapon)) == -1) {
            const int16_t next = int16_t(call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t)>(0x00bd7310)(
                unit_after, int16_t(weapon), 0));
            event->weapon = next == 3 && weapon == -1 ? -1 : next;
        }
    }
    event->only_move = call<D1_GAME_ABI uint8_t(uint32_t)>(0x009828d0)(player);
    return ran;
}
}  // namespace

void control_program_run_with(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event, WeaponChoice choice) {
    const int32_t unit = slot_unit(slot);
    clear_event(event);
    slot_input(player), slot_input(player);  // (read twice for development code that isn't there)
    if (input_held(slot) || !run_program(dt, f2, slot, player, event, choice)) {
        if (unit != -1) hold_event(event, unit, slot);
        return;
    }
    if (!call<D1_GAME_ABI uint8_t()>(0x003f6ff0)()) return;
    // A cinematic: the event is held too, but for one flag and field while 003f7050 says so.
    const uint32_t flag = event->flags & 0x1000000;
    const int32_t kept = event->unknown_3c;
    clear_event(event);
    if (unit != -1) hold_event(event, unit, slot);
    if (call<D1_GAME_ABI uint8_t()>(0x003f7050)()) event->flags = flag, event->unknown_3c = kept;
}

D1_GAME_ABI void control_program_run(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event) {
    control_program_run_with(dt, f2, slot, player, event, nullptr);
}
D1_FAITHFUL(00744990, control_program_run);

}  // namespace d1::omaha
