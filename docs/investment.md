# Investment: progression, rewards and loot

How the client's investment code computes progression, Light, rewards and loot, reconstructed function by
function. The backend (`backend/`, docs/backend.md) runs the same formulas for the server side. The map these
come from is the v43 research handoff (`analysis/research/investment-progression-handoff.md`, §3, §12–§14);
everything here has been checked against the original by a replay test unless it says otherwise.

Source: `src/evil/shared/engine/source/spasaha/investment/` (the path is a proposal), structures in
`include/spasaha/investment/`. Test: `tests/replay/verify_investment_progression.py`.

## Progression steps

A progression definition (definitions manager vtable `+0x478`) has a step table: `+0x05` repeat-last flag,
`+0x08` a tag array of 8-byte steps whose first i32 is the step's cost. A record (type `0x8080176B`) holds a
total and two more accumulators (`+0x04`, `+0x08`) and the definition index at `+0x0C`.

`progression_walk_steps` (`00274af0`) turns a total into the steps completed, the points left over, the cost of
the step in progress and its index:

- no definition, or a step count of 0 or less: completed and index -1, remaining = total, next cost 0;
- the loop runs to the count's low 32 bits (signed) and stops at the first step that costs more than what is
  left (signed compare);
- with the repeat flag the index stays on the last step while the completed count keeps growing. A repeating
  last step that costs 0 or less never ends the loop (B0200);
- the next cost is written only when the index is a real step and its cost is positive, else 0.

The character level is progression index 117 (definitions globals `+0x166`), 40 steps:
0, 900, 4100, 5000, 6000, 7000, 8000, 30 × 9000, 10000, 15000, 20000 (346,000 points for level 40). The replay
test walks this table at every threshold. (The table itself was read from the running game with
`D1_TRACE_LEVEL`; extracting it from the packages is part of the content work below.)

## Where a progression's record lives

`progression_find_record` (`00275a00`) resolves a progression definition index to its record in an investment
context. The definition (vtable `+0x470`) has a scope byte at `+0x04`:

| scope | record |
|---|---|
| 0 account | context slot `+0x08` → account; record at `+0x304c + slot × 16`, slot = i16 at definition `+0x30`. The record's own index is **not** checked. |
| 1 character | context slot `+0x10` → active character; list at `+0x3660` (i32 count) / `+0x3664` (records), first with that index |
| 2 equipped item | equipped-item iterator (`002693a0` over character `+0x2b80`, profile `+0x4804` mask); item from context slot `+0x40`; its record at item `+0x38` if the index at `+0x44` matches |
| other | null |

The index is an i16; the register it arrives in is passed to the definitions manager whole (callers
zero-extend). So a progression is never "the XP": the backend keeps keyed records per owner (account,
character, item) and definition index, as the client does.
