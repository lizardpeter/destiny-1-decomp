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
test walks this table at every threshold. The table was first read from the running game with `D1_TRACE_LEVEL`
and is now extracted from the packages (below), where it is the same.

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

## Applying points to a record

`progression_apply_to_record` (`00275370`; context, cause, target, record, amount → amount used) is the one
place a record's points change. The progression definition is the 0x38-byte row (`include/spasaha/investment/
progression.h`, `ProgressionDefinition`), whose policies (`+0x18`, 0x40 bytes each, `ProgressionPolicy`) decide
a multiplier and caps for the record's current rank:

1. rank cap = `00274c10` (the smallest rank cap of the policies that hold, 0 none); rank = steps completed;
   `00275220` gives the multiplier (the product over the policies that hold, from 1.0) and caps A and B (the
   smallest nonzero). A finite multiplier under 0.001 in size returns the whole amount and changes nothing.
2. scaled = trunc(float(amount) × multiplier) (cvttss2si: out of range gives `INT32_MIN`).
3. Amount ≥ 0: delta = min(next step cost − points into it, scaled) — a grant never crosses more than the step in
   progress (zero-cost steps aside). Amount < 0: delta = max(scaled, −points into the step) when the record is on
   its first step with a nonzero cost, else max(scaled, −points − 1) (it can drop one point into the step below).
4. Caps: if A (or B) is set and accumulator A (or B) + delta passes it, delta = cap − accumulator, not below 0;
   with a rank cap, the total may not pass the points of the first rank-cap steps (repeating tables count the
   last step again).
5. The total and both accumulators move by delta (32-bit wrapping adds). The context's state bytes
   (vtable `+0xc8`) record a change (`+2` = 1) and, if the rank changed or a reached step has an `on_reach` value
   other than −1 (step `+4`), clear `+0`. Each rank reached is reported to `0026a4a0(context, cause, index,
   rank)`; the target's rank budget, unless −1, goes down by the ranks gained, not below 0.
6. Returned: the whole amount if delta is 0, if a positive amount reached the end of a table that does not
   repeat, or if a negative one was on the first costed step; otherwise delta ÷ multiplier, rounded up for a
   positive amount and down for a negative one.

### Grant categories

Points are granted by category, not by progression: `progression_grant_category` (`00274230`; context, cause,
category, amount, snapshot) takes a 0x28-byte category row (definitions manager `+0x468`; 204 rows in the
shipped table): `+4` "for all items", `+8` the progression indices it feeds, `+0x18` counter effects (0x18 bytes:
u16 unlock counter, condition expression at `+8`). For each progression (no definition: skipped) the scope picks
the records:

- account (0): the account slot's record, only if it carries that progression;
- character (1): every record of the active character's list with it (an iterator over the list, skipping
  records whose index is −1);
- item (2): every inventory item whose own progression it is. The target's byte `+4` says whether the item is
  listed in the grant's snapshot (always 1 when the category is for all items), `+5` whether it is equipped.

Each record gets the whole amount through `progression_apply_to_record` in a loop until it is used (or what is
left changes sign), with its rank budget taken from the snapshot (−1 when the snapshot has none; the last match
wins). Then every counter effect whose condition holds, or that has none, adds the amount to its counter
(`0028d4f0`). An amount of 0 applies nothing but still walks the records and adds 0 to the counters.

### Policies

A policy (`ProgressionPolicy`) holds when its clauses, combined with or (mode 0) or and (mode 1, starting
true) by the operator in the table at `0190fba0`, are true (`progression_policy_applies`, `00274fd0`). A clause is
tested only when its field is set:

| field | clause |
|---|---|
| `+0x08` unlock expression (non-empty) | `0028e530(context, expression)` |
| `+0x18` > 0 | rank ≥ it |
| `+0x1c` > 0 | rank ≤ it |
| `+0x20` > 0 (bound given) | rank ≤ bound − it |
| `+0x24` > 0 (bound given) | rank > bound − it |
| `+0x2b` / `+0x2c` | target byte `+4` set / clear |
| `+0x2d` / `+0x2e` | target byte `+5` set / clear |
| `+0x2a` | target rank budget ≤ 0 and not −1 |

With no clause it holds. The values are combined as bytes, so a flag byte other than 0 or 1 is or'ed/and'ed
bitwise. `progression_rank_cap` (`00274c10`) asks it with bound 0 at the record's rank; `progression_policy_terms`
(`00275220`) with the caller's rank and bound. Both read the definition from the bounds-checked slot without a
null check (B0202). The level progression's nine policies (row 117) are in the extracted tags; which hold for a
character depends on its unlock flags, so the backend needs the unlock expression evaluator (`0028e530`) too.

Its caller `00274230` calls it in a loop until the amount is used up (or changes sign), so a large grant walks step by
step with the policies re-evaluated at each rank. With no table loaded, the function reads address 8 once
the multiplier is not negligible (B0201).

### Unlock expressions

A policy clause, and other definitions, hold an unlock expression: a `TagArray` of 8-byte ops `{i8 opcode, pad,
u32 operand}` run as a postfix stack program by `unlock_expression_value` (`0028e590`, jump table `0028e988`) on
the profile's unlock state (profile `+4`: 0x2000 flag bytes, then 0x800 i32 counters). `0028e530` and `0028e570`
fetch the profile through the context (`002601f0`); `0028e560` takes the state directly; `0028eba0` says whether an
expression is non-null and non-empty.

| opcode | effect |
|---|---|
| `1` | push flag `operand`: 1 if its byte is 2, else 0; an index past 0x1fff (low 16 bits) pushes 0 (`0028cfe0`) |
| `0xa` | push counter `operand`; past 0x7ff pushes 0 (`0028d160`) |
| `0xb` | push `operand` |
| `2`, `0x15` | not, negate (on an empty stack the result is 0) |
| `3`, `4`, `5`, `7` | or, and, nor, nand (of values as booleans) |
| `6` and `9`, `8` | not equal, equal |
| `0xc`-`0xf` | `>`, `>=`, `<`, `<=` (signed) |
| `0x10`-`0x14` | `+`, `-`, `*` (wrapping), `/`, `%` (signed; a zero divisor gives 0) |

The stack holds 64 values. Pushing a 65th, or a binary op with fewer than two values, stops the program; the
result is the only value left, or 0 if there is not exactly one. An unknown opcode gives 0. A count whose low 32
bits are 0, or that is not positive, gives 0. `INT32_MIN / -1` and `INT32_MIN % -1` trap in `idiv` (B0203).
The backend's evaluator (`backend/src/progression.rs`) follows this and returns `Trap` where the client traps; a
grant that reaches it has no outcome (the client would have died), so the backend discards it. No shipped
expression was seen to reach it in the differential test below.

## A reward bundle's progression grants

A reward bundle (executed by `002788c0`, below) carries its progression grants at +0x18 as 12-byte rows
`{i16 category, i32 amount, u8 scaled}`. `reward_apply_progression` (`0027a080`) applies them:

1. It walks the character's inventory rows (0x154 rows of 0x20 bytes from character +0x38) with the item-record
   iterator (`00283780` … `00283640`) and notes, for each item whose record has a progression, the item, its row
   and the record's rank (`progression_record_rank`, `00274e30`: the step walk's completed count, -1 without a
   definition). The three lists hold 340 entries, as many as the rows.
2. `progression_grant_list` (`002741c0`) passes each grant to `progression_grant_category` (`00274230`); a scaled
   amount is `cvttss2si(float(amount) * multiplier)`.
3. For each noted item whose rank rose, `00283da0` recomputes its talent grid (record, character +0x4c98, the
   context, the profile's unlock state, the cause, the item); then, if the row is not empty and `00287d50` says a
   talent threshold was crossed between the two ranks, the row's notification entry (`0026df50` on character
   +0x2ab8, kind 3) gets bit 2 at +9.

All three match the original (`verify_investment_progression.py`, `verify_investment_rewards.py`). The talent grid
and the notification list are not reconstructed yet; the backend needs the grid for weapon and armour ranks.
`00274e30` has the step walk's hang on a repeating step costing 0 or less (B0205; none shipped).

## Executing a reward bundle

`reward_bundle_execute` (`002788c0`) runs one reward bundle row (the bundle starts at row +8). Its arguments are
the context, the cause, the grant snapshot, a 0x28-byte reward context (kind, two values, a float scale at +0x18,
the queue byte at +0x20), the bundle, its u16 index (0xffff at the top) and an index stack `{i32 depth, u16[]}`.
In order:

1. Push the index. If the settings object (context +0x18) has bit 2 of +0x2dc, each modifier index (+0x68) goes
   to `0027d430`, which may scale the progression and loot multipliers (both start at 1.0) and set "suppress
   items".
2. The progression grants (+0x18) go to `reward_apply_progression` with the progression multiplier; a grant array
   whose offset is 0 is passed as null.
3. Each consumed item (+0x48, rows `{u16 definition, i32 quantity}`) is removed: quantity 0 means all owned
   (`0026d6e0`), `0026be50` builds the consumption record and `0026d360` applies it.
4. Unless suppressed: each explicit item (+8) becomes a 0x38-byte pending grant of the engine type at
   `*(0197e230)+8` (sized, zeroed and constructed through the type), carrying the reward context's kind and
   values, the character's id (`002710a0`), the quantity, the definition and, unless it is 0xff, the bundle's
   item byte (+0x88); `002710b0` queues it. Then, if the loot table (+0) is not -1 and the definitions have loot
   tables, `0027ab00` evaluates it with a copy of the reward context whose scale is multiplied by the loot
   multiplier.
5. The unlock effects (+0x28 flags, +0x38 values, `0027a330`), each state preset (+0x58, `00278230` kind 3), each
   nested bundle (+0x78, the row from definitions +0x4b0, run recursively), the bookkeeping (+0x8c, `00280870`);
   pop the index.

It matches the original on 20,000 bundles (`verify_investment_rewards.py`). The mutation check caught 17 of 19
changes; the two survivors are in the item type's base-type path, which the original also never reaches (it tests
`flags & 0x40` only after `flags & 0x78` was 0). Nested bundles have no depth limit or cycle check (B0206).
Still to reconstruct: the loot evaluation (`0027ab00`) and its selection and roll functions, the modifiers
(`0027d430`), the pending grant queue (`002710b0`) and the unlock effects (`0027a330`). The loot counts are below.
The 01.33 packages carry no loot tables and only one bundle table, the threshold bundles at root +0x398, whose
250 rows pay unlock effects and nothing else (see "What the client packages lack").

## Loot counts

How many items a loot entry gives is decided by its count policy (`loot_count`, `0027b410`), with the character's
roll state at character +0x4c98: a u32 seed, then one float accumulator per accumulated policy. Every draw advances
the seed as `seed * 0x19660d + 0x3c6ef35f` (the Numerical Recipes LCG) and uses its upper 16 bits.

The policy is a 0x28-byte row of the tag the investment root names at +0x408 (its array at +0x18; definitions slot
+0x200 returns the same tag's +8 array of references to those rows). The type of the tag the row's +4 names picks
one of three families:

| family | type global | what it does |
|---|---|---|
| accumulated | `0197e218` | `0027be50`: add the scale to the policy's accumulator, read the chance curve (+0x18, `01017850`) there, clamp it to [0, 1]; draw once (always); if the chance is positive and not below draw / 65535, pick a count from the weighted values (+8, a second draw). `0027bc30` puts the accumulator back to 0 after an entry gave items. |
| weighted | `0197e220` | pick a count from the weighted values (+8) |
| by rank | `0197e228` | `0027bf80`: only with a source item; its record rank (`00284960`), then the weighted values of the last rank row (+8, rows `{i32 min rank, values}`) it reaches |

A weighted pick sums the i16 weights with 16-bit wrap and makes no draw when there are no values or the sum is not
positive; otherwise bucket = (draw * sum) >> 16 and the first value whose running weight (16-bit) exceeds it, or
the last. The accumulated family is a pity counter: the chance of a drop grows with the scale accumulated since
the last one.

All nine functions match the original (`verify_investment_loot.py`, 20,000 cases each, the lerp and curve in
`engine/math/curve.cpp` included). The mutation check caught 27 of 34 changes; the seven survivors are
equivalent (lerp operand order, the curve's `x - last >= 0` against `x >= last`, an early exit from the slot
search over distinct rows, `slot < 0` against `slot == -1`, the chance's clamp to 0 and `>` against `>=` at the
clamp to 1, a NaN-only comparison on a value that is never NaN). The slot search counts with an i8 and never ends
with more than 127 policies (B0207).

## What the client packages lack

The 01.33 investment root (`80a58001`) has a handle of -1 at 13 offsets: +0x68, +0x78, +0x1c8, +0x218, +0x388,
+0x3a8, +0x3b8, +0x3c8, +0x3d8, +0x3e8, +0x3f8, +0x408, +0x418. Among them are every table the reward code above
pays from:

| root | accessor | what reads it |
|---|---|---|
| +0x3f8 | `+0x1f8` (`0025ec30`, null for -1), `+0x4b0` | reward bundles (0x98-byte rows): `002788c0` |
| +0x3e8 | `+0x1f0` (`0025ebb0`), `+0x4b8` | loot tables: `0027ab00` |
| +0x3d8 | `+0x208` (`0025eda0`) | loot selections: `0027b640` |
| +0x3a8 | `+0x218` (`0025eea0`) | loot roll modifiers: `0027b910` |
| +0x408 | `+0x200` (`0025ed20`), root `+0x408` | count policies: `0027b410`, `0027bd80` |
| +0x3c8 | `+0x228` (`0025efa0`), `+0x4a8` (`0025b590`, 0x18-byte rows) | an activity's incident reward entries: `0027a430` walks the activity definition's `+0x48` list `{expression, u16 entry}` and takes each entry through `+0x4a8`; `00278ff0` runs the bundle at entry `+0x20` |

The handoff reached the same conclusion from the other direction (§188, §322: 4,911 item-use descriptors name a
loot selector and 765 a bundle, but no table holds what they name). The packaged client carries the code that
executes bundles and rolls loot, faithfully reconstructed here, but not the data: in retail that ran with the
server's own tables. So the backend can run these formulas exactly, but the client's packages cannot tell it what
a bundle or a loot table contains. That is recorded as a blocker, not filled in:

- **Blocker:** reward bundle, loot table, loot selection, roll modifier and count policy contents for 01.33. No
  payout is invented in their place.
- The one bundle table the client does carry is root +0x398 (tag `80a5e243`, accessor `+0x1e8`, `0025eb30`):
  250 rows of 0x98 bytes from +0x30, each a u32 hash, a u32 and a bundle at +8. In all 250 the bundle has no loot
  entry (-1) and empty item, grant, consumed, preset, modifier and nested arrays; every one sets unlock flags and
  values (+0x28 to +0x48) and nothing else. They pay unlocks, not items or progress.
- The X360 internal alpha (3 Dec 2013, build 36735) does not fill the gap. Its investment root is tag `808e2002`
  (class `80801b2d`, 528 bytes, in `360_investment_globals_0071_0.pkg`; `tiger.py` reads version 11): 64
  handles at an 8-byte stride from +0xc, against 89 at a 16-byte stride in 01.33. The R2 upload holds the
  alpha's packages only, no executable, so its tables are matched to retail's by position and shape (class ids
  differ between the builds):

  | alpha slot | retail | what it is |
  |---|---|---|
  | 40, 41 | +0x388 | -1 (the alpha has two here, retail one) |
  | 42 (`808e205b`, 50 rows) | +0x398 (250 rows) | the table before the stripped group in both; see below |
  | 43, 44, 45 | +0x3a8 to +0x418 (8 slots) | -1 in both: the server-only group (bundles, loot, selections, modifiers, count policies) |
  | 46 (8 bytes, no array) | +0x428 (no array) | the global site selector scalar |
  | 63 (20 bytes, no array) | +0x598 (40 bytes, no array) | the last slot in both |

  So the alpha's client packages strip the same group retail's do, at the same place; retail has five more
  slots in it. Alpha slot 42's rows (class `80801843`, 0x1c bytes: a u32 hash and three nested arrays of
  classes `8080183b`, `8080183d`, `8080183f`) hold no item hash and no tag handle anywhere in their 121,604
  bytes; they are not reward bundles in retail's shape, and without the alpha's code their fields stay unread.
  Of all 59 alpha tables, only two hold item hashes: slot 30 (983 item definitions: `{u32 hash, u32 0, u32
  handle}`, each item tag 48 to 458 bytes with two short arrays and no loot or reward data) and slot 51 (709
  u32s: the item hashes in slot 30's order plus 86 other hashes, an index). Nothing in the alpha says what a
  bundle or a loot roll pays. The alpha's host-only packages (`360_hostonly_*`, mission content) remain for
  the mission scripts; there is no server package.
- Bungie's public Destiny 1 manifest ([bungie-manifest.md](bungie-manifest.md)) has the same item, objective,
  progression, perk, talent grid and unlock flag sets as these tables, and adds reward pools (vendor packages'
  guaranteed and possible items, item sources) and vendor stock with prices, but no chances, weights or
  counts. It narrows the blocker to pools; it does not close it.
- What the client does carry and the backend can pay from today: progression grants on item-use descriptors
  (1,232 rows), progression curves and policies, grant categories, and the activity-specific selectors the
  handoff lists as present.

## A stat over the equipment

`equipment_stat_total` (`002661e0`) totals one stat over a character's equipped items. Its arguments: a stat
context (passed on to `00281930` and `00281d80`), a header whose byte +2 starts the iterator, the equipment
entries and slot mask, the item resolver, a flag byte, the stat, an override table and a list of excluded slots.
If the override table is active (+0xc) and one of its seven entries `{u8 stat, i32 value}` (from +0x10) is the
stat, that value is the answer, with no adjustment. Otherwise the iterator (`00269470`, vtable `0190fa40`) visits
the equipped slots; a slot in the excluded list is skipped; a slot with an item resolves it (`002601c0`) and takes
the definition from the item's u16 at +0x24, a slot without one uses its default definition (`00269540`), both
through definitions manager +0x410. Each adds `0026fa00(definition, item, stat, flag, null)` times
`00281930(definition, stat, context)` (32-bit, wrapping; the factor is computed first). `00281d80(context, stat,
total, &total, null)` then adjusts the total in place, and the adjusted value is returned. Matched over 20,000
cases (`verify_investment_stats.py`); the stat functions themselves are not reconstructed yet.

## The backend's progression code

`backend/src/progression.rs` is the Rust form of the reconstructions above: the step walk, the unlock
expressions, policies, rank cap and terms, applying to a record and its loop, and the grant category, with the
same 32-bit wrapping, `cvttss2si` and order of effects. It reads the definitions from the extracted tags
(`backend/build.rs` embeds `analysis/ps4-0133/investment/`). `tests/replay/verify_backend_progression.py` runs
the original chain from `00274230` down on the same real definitions and the same random grants (all 204
categories, account, character and item records, snapshot items and rank budgets, unlock states) and requires the
Rust to give the same records and the same rank-reached and counter-add events in the same order: 6000 grants,
identical (measured: 2432 changed records, 1268 reached ranks, 1056 added counters). Since the shipped
expressions use little of the unlock evaluator, 20,000 random programs also go through the original `0028e590`
and the Rust evaluator: identical, the 98 that trap included. The derived-state refresh a reached step with
`on_reach` asks for (context state +0xc8) is client-side and not modelled.

What the test does not cover: modes other than 0 and 1 (none shipped), a raw equipped byte other than 0 or 1
(the backend keeps a bool), and unbounded totals and amounts on repeating tables, where the original and the Rust
are both quadratic (B0204): ranks reached on such a table are kept to thousands. Mutations of the Rust that the
test does not catch, all unreachable with the shipped definitions: a multiplier threshold of 0.01 for 0.001 (the
shipped multipliers are 0, 1.1, 1.25 and 1.5), `>=` for `>` against cap A (equal deltas), the budget's clamp at 0
(a budget reaches -1 only by gaining two ranks in one step of a `needs_no_budget` progression), the repeat
index of a rank cap above a repeating table's step count, and masking the combined clause to bit 0 (the Rust
combines only 0 and 1; the client's bytes other than 0 and 1 come from an equipped query the backend keeps as a
bool). 15 of 20 mutations are caught.

## Who runs it

Static evidence so far (not yet traced in the running game):

- The rank-reached callback `0026a4a0` (and its siblings `0026a300`, `0026a3e0`, `0026a570`, `0026a640`, the
  counter callbacks) checks the incident engine at `*0x2651be0` (`0024ba50`; its vtable `+0` says whether to go
  on), then builds an incident handler on its stack with the vtable at `0190a120`, whose type info is
  `c_incident_worldserver_shim` (name string `015b6f80`), and dispatches through `0024bd30`.
- Slot `+0x18` of that vtable is `0024c9c0`, the only caller of the incident reward evaluator `00278ff0`
  (→ `002788c0` reward bundles → `0027a080` → `002741c0` → `00274230`). So the client carries the world
  server's incident → reward path as a shim; the incident engine pointer is set once, by `005416d0`.
- The prologue's mission logic (phases, objectives, script objects) is not in the client at all
  (findings-log, 2026-10-15): it ran on the activity host. Its completion and completion rewards are therefore
  script-driven, and the alpha's host scripts (docs/mission-scripts.md, to come) come before the in-game
  prologue run.

Still to establish at run time: whether the retail incident engine says yes at `*0x2651be0` (the client then
evaluates rewards itself as the shim) or no (the world server's results arrive by replication only), with one
kill and one level-up traced on `0024c9c0`, `00278ff0`, `00274230` and `00275370`.

## Incidents to the world server, and what the backend pays

Three investment messages carry an incident to the world server: `0x130` (request `80801802`), `0x131`
(`8080184e`) and `0x4c2` (`8080181b`), each two u64s and the incident payload `8080097d` (kinds, values, a
metadata blob), answered with a 4-bit status. In headless patrols on the Cosmodrome, with emotes and the trigger
held, the client sent none of them; the one incident it sent went to the activity host (message 18, 83 bytes,
once per run). What an incident pays is in the activity's incident reward entries (root `+0x3c8`, above), which
the client packages do not have.

Which progressions a payment reaches is the client's own data. Grant category 114 (`9ac9edfd`) is combat
experience: the character level (117), prestige (118), display xp and base item level, and every weapon, armour,
ghost and subclass progression of the items the grant lists (`all_items` off). Category 119 is the same over
every item. `backend/src/rewards.rs` applies a category to the active character with its equipped items listed,
on the state the policies test: the flags the backend sets, then the release schedule at the server time (root
`+0x518`: 8,476 rows `{i16 flag, i16 state, i64 time}`, applied in order once their time is reached; scope 12 of
`0x28BC60` does the same, then the weekly rotations of `0028d5e0`, which the backend does not run). The level
policies give, with the costs 0, 900, 4100, 5000, …:

- a cap of 40 with The Taken King released (435, from the schedule) and owned (5021), 34 without either, 7
  without The Dark Below (2668);
- a hold at level 2 (from rank 2 on, multiplier 0) while character flag 2867 is false. Nothing public says what
  sets 2867 (no activity has it as its completion flag); the imported characters are all past level 2.
- multipliers of 1.1 (5005, 4745), 1.5 (2585) and 1.25 (2233 or 2211).

The backend pays kills and completions through `rewards::activity_event`, called by the activity host (the
player's own connection pushes the changed profile on its next 100 ms tick), with
placeholder amounts that are ours, not Bungie's: 50 combat experience a kill and 2,500 a completion (a new
character reaches level 2 on one completion). A completion also drops one piece of gear (`backend/src/drops.rs`), and sets the activity's completion flag on
the character (`rewards::complete_activity`: Bungie's manifest names it, the client's flag storage gives its
index), the flag the Director's nodes test, so the next missions open as they did for an imported account.
Completing A Guardian Rises (the prologue) also takes the character past the opening story, as the import does
for a character past level 1: its 2838 false, the account's 836 and the veteran flags true. Those flags'
effects are traced in the client; that the servers set exactly these on the prologue's completion is our reading.
Seen in the game (headless, a copy of Dattowatto's account with flag 101 cleared on every character,
`D1_WATCH_FLAGS=101`): the client read flag 101 as false at sign-in; when patrol 93 (Patrol the Cosmodrome)
completed, the backend set it, and the client read it as true from the pushed profile while still in the patrol.
Real data: the activity's level (the manifest's row for the activity table's hash), the item's level, quality range
and required level for its source nearest that level (`item_sources.tsv`), and its grid instance (grid instance
init, above). Ours, a placeholder: one drop per completion, picked with equal weight among the Uncommon to
Legendary weapons and armour the character's class can use with a source within 2 levels of the activity's. A
drop for a slot that already holds 10 items (the equipped one included) goes to Lost Items while it has room,
and is not made once Lost Items is full too (Lost Items, below). Currencies and materials are not dropped: the backend keeps none, and where the
profile carries them is not traced. Seen in the game (headless, a copy of Dattowatto's account with a drop made
for the highest-level activity, row 651, level 42, equipped as the primary weapon): the client computed the
dropped weapon's attack (item row 5176, level 41, quality 16) as 225, the value the backend's own computation
(`item_stats::stat`) gives, and the character's Light over the equipment went from 400 to 379. The drop was put
in the account directly. A completion seen in the game: patrol 93 (`D1_LAUNCH_ACTIVITY=93:60`) with `D1B_COMPLETE_AFTER=60` (the activity host's research switch) dropped a Pompeii-LR3 (Uncommon sniper rifle, level 4, quality 0, required level 4) and paid 2,500 combat experience (the character was at the level-40 cap, so its total rose without a level); the player's connection pushed the changed profile (9,063 bytes) 70 ms later and the client stayed in the patrol with no error for the next two minutes. Kills are not paid in the game yet: the activity host does not decode the squads' alive counts. `D1B_TEST_XP=<amount>` (research) grants that much combat
experience at every character state report and pushes the profile, to see the client take a level reached
mid-session.

## Where the definitions come from

The client reads every investment table through its definitions manager (`0025a550` returns `*026527e0`,
vtable `0190cf40`). Slot `+0x08` resolves the **root** tag from the handle at manager `+0x0c`; each table
accessor reads a tag handle at a fixed offset of the root and returns that tag's data `+ 8`. For example:

| accessor | root offset | tag (01.33) | what |
|---|---|---|---|
| `+0x68` | `+0xa8` | `80a5ffb4` (class `80801950`) | globals: `+0x166` level progression index (117), `+0x168` 124, `+0x16a` 118 |
| `+0x1b8` (used by `+0x470` checked and `+0x478` unchecked) | `+0x338` | `80a5ffc4` (class `80801779`) | progression definitions, 0x38-byte rows |

The root is tag `80a58001`, the only tag of class `80801750`, in `ps4_investment_globals_012f`. It names 76
tables (about 2 MB). `tools/packages/investment_definitions.py` writes the root and every table it names,
byte-exact, to `analysis/ps4-0133/investment/` (generated; `index.tsv` lists offset, hash, class, size and
sha256). The backend reads those bytes with the same layouts as the client.

**Correction to the v43 handoff (§12.3):** the "steps" definition (`+0x478`) and the "policy" definition
(`+0x470`) are the same 0x38-byte row of the progression table; `+0x470` only adds a bounds check. Row layout:
`+0x00` u32 hash, `+0x04` scope, `+0x05` repeat-last, `+0x08` steps (8-byte rows: i32 cost, i16 at `+4`),
`+0x18` policies (0x40-byte rows), `+0x30` i16 account slot.

Row 117 (the character level) from the packages: scope 1 (character), 40 steps 0, 900, 4100, 5000, 6000, 7000,
8000, 30 × 9000, 10000, 15000, 20000 (each step's `+4` is an i16 such as 2532, 2543, ...), and nine policies
(multipliers 1.1, 1.25, 1.5 and rank caps 7, 34, 40 behind unlock expressions). Row 118 is a single repeating
step of 25,000.

## Item definitions

The client names an item by its **index**: the row of the inventory item map (root `+0x288`, tag `80a5ffbe`).
The definitions manager's slot `+0x410` resolves an index to its definition. Each map row is 0x18 bytes
`{u32 item hash, 12 bytes, u32 definition tag, 4 bytes}`, and the definition tags (class `80801806`, one per item,
in packages `0131` and `0132`) hold:

| offset | what | read by |
|---|---|---|
| `+0x78` | u32 item hash (the map row's) | |
| `+0x84` | i32 the most units one stack holds (Bungie's `maxStackSize` for all 577 items that stack more than one) | |
| `+0x88`, `+0x89`, `+0x8a` | u8 item slot code (also the inventory bucket, "Inventory lists" below), required level, tier | can-equip check `00269a50` (slot); every inventory list walk (bucket) |
| `+0x8b` | u8: 1 when every unit is an instance of its own, 0 when units stack (Bungie's `instanced` for 8,542 of 8,609 items) | stack counter `0026be90`, remover `01017320` |
| `+0x18` (relative) | equip block: `+0x00` list of requirement lists (unlock expressions, 8-byte instructions `{i8 opcode, i32 operand at +4}`; all must hold), `+0x14` i32 exclusive group (exotics share one), `+0x18` i8 equipment slot row | `00269a50` |
| `+0x50` (relative) | stats: list of `{u8 stat, 3 bytes, i32 value}` | item stat value `0026fa00` |
| `+0x58` (relative) | i16 talent grid: a row of the talent grid list (`talent_grids.tsv`) | an instance carries it at instance data `+0x20` (`00283da0`) |
| `+0x60` (relative) | arrangement: `+0x00` list of `{i8 key, u8, i16 gear}` (key -1: the base gear), `+0x20` the gear parts, `+0x60` i16 weapon sandbox pattern (-1 none) | |

A relative offset is an i64 from its own position (0: absent); a list is a TagArray `{i64 count, i64 offset}`
whose data starts `offset + 0x18` bytes after it. `tools/packages/item_table.py` writes all 8,609 items to
`analysis/ps4-0133/investment/items.tsv`, and the tools workflow regenerates it from the real packages and
requires it byte-identical. Every item that can be equipped has an equip block (5,296 do); the slot code alone
does not say so (481 definitions with an equipment slot code have none).

An item's class is the class whose unlock flags its equip requirements name: Hunter 2488–2493, Titan 2510–2515,
Warlock 2517–2522 (ranges from the earlier repo's notes, which stopped one short: 2493, 2515 and 2522 are the
only flag the subclass items require besides 2480 for the second subclasses). All 3,070 classes this gives
agree with the class Bungie's manifest gives the same hash. The other class-limited items in the manifest
(222) carry no class flag in their requirements. Their names are not in the definition: the display tags (`80a5ff9c`, one per item)
point into localized string banks that nothing here decodes yet, so the backend takes names from Bungie's
manifest by hash.

This replaced `backend/data/items.json`, written by a tool that is in neither repo. The two agree on hash,
definition, slot, level, tier, stats, pattern, base gear and gear parts for every item, except where the old
file left values out: it dropped 610 all-zero stat lists, and it gave a slot to 1,522 items that cannot be
equipped while leaving it off 229 that can (187 of them emblems).

## Inventory lists

What a character or the account has is a list of entries `0x808016E0 {i16 item index, i64 instance id, i32
quantity, i32, u32 flags}`. There are two lists: the character's (active character member 3 at `+0x30`,
`0x80800F9F {i32, 340 entries}`) and the account's (profile member 6 at `+0x4C0`, `0x80800FE6 {i32, 326
entries}`). An entry with index -1 is free: the list iterator `01017460` skips them (`01017450`) and the
free-entry counter (`0026c5..`) counts them. Every entry is sent; the client walks all of them, not the first
member's count (the world loader `0x554B90` loads the gear of each entry with an instance id).

The lists are cut into fixed sections, one per **inventory bucket**. The bucket table is root `+0x108` (tag
`80a5ffb6`, definitions manager slot `+0x98` → `0025d480`): at `+0x84` the count (39), at `+0x88` rows of 0x14
bytes `{u8 bucket code, i32 first entry @+4, i32 entries @+8, i32 @+0xc, u8 list @+0x10 (0 the character's, 1
the account's), u8 @+0x11, u8 @+0x12}`. An item's bucket is its definition's `+0x88`. The client looks for an
item only inside its bucket's section: the stack counter `0026be90` (does the profile hold at least N of an
item) sums the quantity of the section's entries with the item's index, or, for an item whose units are
instances (`+0x8b`), matches the instance id; the entry finder (`0026c3..`) and the remover (`0026d120` →
`01017320`, which takes units from the section's last entries first) walk the same range. Some sections:

| bucket | what (Bungie's names for its items) | list | entries |
|---|---|---|---|
| 5 | materials | character | 0–19 |
| 1 | consumables | character | 20–39 |
| 6 | subclasses | character | 40–42 |
| 7–11 | helmet, gauntlets, chest, legs, class item | character | 10 each from 43 |
| 2, 3, 4 | primary, special, heavy weapons | character | 10 each from 93 |
| 32, 33 | Vanguard Marks, Crucible Marks | character | 278, 279 |
| 22, 23, 24 | the vault's sections: armour, general, weapons (no item names these; the vault vendor's transfers) | account | 20–127, 128–199, 200–307 |
| 16, 20 | the postmaster's Messages, Lost Items | character | 169–188, 189–208 |
| 21 | the postmaster's Special Orders | account | 0–19 |
| 31, 34, 35 | Glimmer, Silver, Legendary Marks | account | 308, 309, 310 |

So currencies and materials are entries like any other item, whose units stack in the quantity, at most the
definition's `+0x84` per entry, with no instance id and no item object. The entry's last i32 is a flags word:
the remover ORs together the flags of the entries it empties, and the transfer status (`0026f2..`) carries its
bit 0 through; what the bits mean is not traced. The middle i32 has no reader found yet.

**Which bucket is which.** Root `+0x268` (tag `80a5e238`, definitions manager slot `+0x158`) is a TagArray of 40
u32 bucket hashes, and `0025b0e0(manager, i8 bucket)` reads it by bucket code: code *n* is row *n*. Bungie's
manifest (`DestinyInventoryBucketDefinition`) names every hash, and each code traced above gets the bucket it was
seen to hold (1 consumables, 2–4 the weapons, 5 materials, 6 subclasses, 7–11 the armour, 22–24 the vault's
Armor, General and Weapons, 31–35 the currencies). The rest: 12 ships, 13 vehicles, 14 ghosts, 15 missions, 16
Messages (`BUCKET_MAIL`), 17 a five-entry bucket with no identifier, 18 hidden, 19 temporary, 20 Lost Items
(`BUCKET_RECOVERY`), 21 Special Orders, 25 emblems, 26 bounties, 27 shaders, 28 emotes, 29 ornaments, 30 horns,
36 artifacts, 37 quests, 38 and 39 record books. (The manifest's own fields do not tell the postmaster's three
apart: all are location 4, 20 items, order 0.)

**Vendors move items between sections.** The vendor list is root `+0x578` (tag `80a5ffcf`, definitions manager
slot `+0x2d8` → `0025fd30`): 124 rows of 0x18 bytes `{u32 vendor hash, 12 bytes, u32 definition tag @+0x10, 4
bytes}`; slot `+0x550` (`0025b9c0`) resolves a vendor index to its definition (class `0x8080171c`, vendor hash at
`+8`). A definition's list at `+0x48` (i64 count, relative offset at `+0x50`, elements 0x10 bytes after it) holds
2-byte rows `{u8 from bucket, u8 to bucket}`. A transfer through a vendor (`0026d970`) finds the row whose `from`
is the item's bucket (`00290a30`), checks the item (`0026d850`: error 8 when the definition's `+0x8c` is set and
`+0x88` is not the destination, 7 when the profile does not hold it, 9 when it is equipped) and moves it into the
`to` bucket's section of that bucket's list (`0026c0e0` → `01016100` for the account's list, `010170b0` for the
character's); 255 means the item's own bucket (`0026c0e0` takes -1 as the definition's `+0x88`), which is how an
item comes back out of the vault or the postmaster. `tools/packages/vendor_table.py` writes them
all (`analysis/ps4-0133/investment/vendors.tsv`). Three vendors have rows: the Vault (row 26, 892630493 in
Bungie's manifest) and the two Postmasters (rows 20 and 36):

| vendor | from | to |
|---|---|---|
| Vault | armour 7–11 | 22 |
| Vault | weapons 2, 3, 4 | 24 |
| Vault | materials 5, consumables 1, 12, 13, 14, 25, 27, 28, 29, 30, 36 | 23 |
| Vault | its own 22, 23, 24 | 255 (back to the item's own bucket) |
| Postmasters | 16, 20, 21 | 255 (to the item's own bucket) |

So the vault keeps an item in the section its bucket transfers to, and keeps subclasses (6) and the character
currencies (32, 33) not at all. The item screens check a transfer with `0026d970` (`00a0d...`, `009f..`) and
their action 7 (`00a29d30` → `005526a0` → `0027e910`) sends request `0x195` `0x808018CE {i8 vendor, i8
category, i64 instance id @8, i16 item index @0x10, i32 quantity @0x14}`, answered with `{status {i4, i32}}`:
the vendor is a vendor list index, the category the bucket the item is in now (the `from` of the row).

`backend/src/inventory.rs` reads the bucket table and lays out both lists: each item at the first free entry of
its bucket's section (a stack over several entries when it holds more than one entry's most). The account's list
holds the account's stored items (`vault`), each in the section the vault's row gives its bucket (an
account-bucket item, Glimmer, its own), and the account-bucket items the characters carry; a vault item of a
bucket the vault does not take is not sent. A completion pays 250 Glimmer (a **placeholder**) into it. A drop
that finds its section full goes to the character's Lost Items (bucket 20, `lost_items`; with those full too there
is no drop: what the servers did then is not known), and is sent in that section of the character's list with an
item object like a carried item's. The vault's instanced items get item objects owned by the account
(`gear::owned_item_values`, owner scope 0). A `0x195` through the vault moves the item between the active
character's items and the vault's (`inventory::transfer`): a stack is split by the quantity asked and merged at
the other end, an equipped item does not move, and the destination section must have room; the profile is then
pushed. A transfer the backend refuses is answered all the same (no failure status is known) and nothing moves.
A `0x195` through a postmaster for bucket 20 claims a Lost Item back into its own section, if it has room;
Messages and Special Orders are not kept, and transfers of them are refused. Seen in the game (headless, a copy of
Dattowatto's account with every gear section of all three characters filled to 10 by copies of their own items,
`D1B_COMPLETE_AFTER=60` on a patrol): the completion's drop went to Lost Items, the client took the profile push
that carries it (19,291 bytes) and stayed in the world six more minutes, and counts the 250 Glimmer paid. The
postmaster's screen showing it, and claiming it there, are not seen.

Seen in the game (headless, a copy of Dattowatto's account with 12,345 Glimmer stored for the account and 40
Vanguard Marks on each character; `D1_TRACE_LEVEL` asks the client's own stack counter): in orbit the client
counts 12,345 Glimmer and 40 Vanguard Marks. Patrol 93 with `D1B_COMPLETE_AFTER=60` paid 250 Glimmer; the next
start counted 12,595, and after that run's completion and push the client counted 12,845 while in the world.
The equipment resolves from the sections: the client's own totals over it are Light 400 and Intellect, Discipline
and Strength 213 / 314 / 198, as before and as on Bungie.net.

## Talent grids

An item instance names its talent grid by its **row** in the talent grid list (root `+0x468`, tag `80a5e227`:
1,405 rows of 24 bytes `{u32 grid hash, 12 bytes, u32 grid tag, 4 bytes}`). The definitions manager's slot
`+0x4e0` resolves a row to its grid. The grid tags (class `80801963`, 1,225 distinct, in packages `012f`, `0132`
and `0133`) hold the nodes as a TagArray at `+0x10`, 0x40 bytes each:

| node offset | what |
|---|---|
| `+0x00` | u32 node hash |
| `+0x18` | TagArray of steps, 0x90 bytes each; a step starts with the TagArray of its variants, 0x58 bytes each: stat entries (TagArray at variant `+0x10`, 0x10 bytes `{i32 fixed value, f32 minimum weight, f32 maximum weight, i8 stat table row, i8 roll byte index}`), perk table rows (TagArray of u16 at variant `+0x20`) and the i16 level bonus at variant `+0x48` |
| `+0x28` (relative) | i8 roll byte index (-1: none) |
| `+0x30` (relative) | unlock expression |
| `+0x38` | u32 exclusive set (`811c9dc5` none): of the nodes with the same value one at a time is active (`00284ca0` finds it) |
| `+0x3c` | flags: bits 0-1 the node activates by the item's level, bit 2 by an unlock |

An instance (inventory item member 5, at item `+0x38`) carries the grid row at `+0x20`, one byte per node at
`+0x22` (36) and 8 roll bytes at `+0x46`. From `00283da0` (activation) and `00286770` (the grid's level bonus):

- a node byte is the number of the node's steps that are activated;
- a node with one step and a roll byte shows variant `roll byte % variants` of that step;
- a node with several steps and a roll pointer is a random pick: its byte is the picked step + 1, and while it
  is 0 the client picks when the node activates (`roll byte % steps`, or its own random number when the index
  is -1);
- `00286ce0` scales a grid stat between its minimum and maximum by `roll byte / 255`.

**What a step costs, and the grid's material choice.** A step's requirement sets are a TagArray of u16 at step
`+0x20` (the client's step pointer is 0x10 further on, so `00285190` reads it at `+0x10`). With one set the step
costs that set; with more it costs the set the instance's byte at `+0x4e` names. Grid instance init
(`00283b20`) sets that byte at random below the grid's byte `+0x32` (the number of choices: 0 in 322 grids, 1 in
97, 4 in 986). A set is a row of the requirement set table (root `+0x458`, tag `80a5e242`, definitions manager
slot `+0x4e8` via `+0x2e8`, checked by `00271d30`): 737 rows of 16 bytes `{u32 hash, u32, i64 offset relative
to itself}` to a TagArray of 12-byte entries `{u16 item row, u16, i32 count, u16 flags}` (flags 1: the item is
taken; Glimmer's entries carry 0x101, and Bungie.net marks those `omitFromRequirements`). Every list of the
committed grids holds one set or one per choice. In the ghost shells' grid (row 1342) the upgrade nodes cost
sets 641 to 644: Glimmer 400 and five Spinmetal, Relic Iron, Helium Filaments or Spirit Bloom. Bungie.net's item
pages list what a node still costs (`talentNodes[].materialsToUpgrade`); for the saved account's two shells it
is Relic Iron, choice 1. A second TagArray in the table (at `+0x18`, 186 rows) is not traced.

**Requests from the item screens.** `00a43860` sends three talent grid requests, each `{item id, node}` and
answered with `{status, i32}`: `0x321` activates a node (checked first by `00284e10`), `0x322` makes a node the
active one of its exclusive set (checked by `00286130`; armour's Intellect / Discipline / Strength choices and
weapons' scopes are such sets), `0x324` activates a node with another item (`0026f260`, a third u64). `0x323`
`{item id, {2 x i8, i8}, u3}` has no sender in this build. The client only checks; what the server then did is
not in it. The backend (`gear::grid_request`) infers it from the checks: activation raises the node's byte by
one, a swap gives the node the other's byte (at most its own number of steps) and the other none. The variants'
perks Bungie.net's list does not show stay as reported; those a change turns off and on are taken out and put in.

A variant's perks only partly agree with Bungie.net's: of the saved account's 48 items with a grid, the
simulated perks of the variants their active nodes pick equal Bungie.net's list for 24. The others have more
perks than the list, and a few list a perk no active variant has (the damage type's, perhaps). Not traced.

**Ability slots.** A variant's first TagArray (variant `+0x00`) holds 16-byte slot entries: i8 node / step /
entry of the entry it refers to at `+8` / `+9` / `+10` (-1: none), i8 id at `+0xb` (-1: none), i8 slot at `+0xc`.
Only the nine subclass grids (rows 130 to 135 and 888 to 890) have entries that name anything; their ids are the
abilities. Instance data member 1 (`+0x10`, 5 x `{2 x i8, i8}`) holds five places `{node, step, entry}`, and the
character build (`00288500`) resolves each place of the equipped subclass (`00285fd0`, in the variant the
instance picked) and copies the entry's id into the build (`+0x10`, `+0x54`, `+0x98`, `+0xdc`, `+0x120`).
`00284290` computes the five places, when grid instance init (`00283b20`) has activated a node:

1. Walk the active steps (iterator vtable `0190fec0`/`0190ff20`, `00282790`): nodes in order whose byte is not 0;
   a node with one step or no roll pointer gives steps 0 to byte - 1, any other its step byte - 1; of each step
   the entries of the variant the instance picked (`00284240`: with one step and a roll byte index, roll byte %
   step 0's variants; else step 0's last variant).
2. The mask (`00283000`): the ids of every active entry, less the ids of the entries those refer to (a perk that
   upgrades an ability takes its place).
3. Each active entry whose id is in the mask follows its references in variant 0 to a root, counting them
   (`00285e60`); of each root the entry with the most references wins.
4. A slot that held a place keeps the winner of that place's root, or is emptied; a root left over goes to the
   slot its root entry names (`+0xc`) when that is empty; empty slots then take the remaining roots in order.
   With no active entries every slot is emptied.

An empty slot is the default of the slot type (`01017af0` copies it from `0295b53c`, set from the type's
reflection data at run time). The backend's port is `backend/src/grid_slots.rs`;
`tests/replay/verify_backend_slots.py` runs it and the original on the nine grid tags and on synthetic ones.

**A new instance.** Grid instance init (`00283b20`: grid row, context, instance, generator state) copies an
80-byte template (`0295b490`, built once from the instance type's reflection default, flag `0295b4e8`; in the
game: record progression -1 at `+0xc`, empty ability slots `{-1, -1, -1}`, grid row -1, the rest 0), sets the
grid row (`+0x20`) and the progression of the instance's record (`+0xc`) to the grid's i16 at `+0x30`, and then,
with a generator (an LCG, `state * 0x19660d + 0x3c6ef35f`, each draw `state >> 16`):

1. the material choice (`+0x4e`): `draw * choices >> 16` when the grid has two or more, else 0 (with no generator
   init stops here);
2. each roll byte: `draw * (max + 1) >> 16`, with `max` the byte at `+4` of each 8-byte row of the grid's roll
   table (TagArray at `+0x20`; at most 8 rows in the data);
3. auto activation (`00283da0`) with the unlock state of the context (`002601f0` + 4; none without one). The rank
   is that of the record (`00274e30`: the steps of the progression its total pays for, -1 without the
   progression; a repeating last step that costs nothing never ends). Each node whose flags have bits 0-2 and
   whose exclusive set has no other active node activates:
   - one with no roll pointer or fewer than two steps step by step, while the next step opens: its unlock
     expressions (step `+0x10`, all must hold, `0028ea60`) for flag bit 2 with an unlock state, or its level
     (step `+0x34`) at most the rank for bits 0-1;
   - any other once, if still 0, when its block (relative at node `+0x30`: expressions at `+0`, level at
     `+0x24`; no node has one in 01.33) opens it the same way: byte = step + 1, the step `roll byte % steps`
     or, with roll index -1, `draw * steps >> 16`.

   When a node activated, the ability slots are computed (`00284290`, above).

The backend's port is `backend/src/grid_init.rs`; `tests/replay/verify_backend_grid_init.py` runs it and the
original on the nine grid tags and on synthetic grids with roll tables, blocks and unlock expressions, generator
state included. The backend gives every item it makes itself this way a new instance (`gear::make_instance`):
for now the starting subclass of a new character. It seeds the generator from the instance id; what Bungie's
servers seeded it with is not known.

`tools/packages/talent_grids.py` writes every grid's nodes (steps, roll byte index, flags, variants per step,
exclusive set), what each variant gives (level bonus, stat entries, perks), the grid's number of material
choices, each step's requirement sets, the slot entries of the grids that name any, the roll table's maxima, the
grid's progression and what activates the nodes that activate by themselves (step levels and unlock
expressions, node blocks) to
`analysis/ps4-0133/investment/talent_grids.tsv` (and those grids' tags to `analysis/ps4-0133/investment/grids/`),
and `item_table.py` writes each item's grid row. The tools
workflow regenerates both from the real packages and requires them byte-identical. 5,015 items name the grid
whose hash Bungie's manifest gives the same item; for 67 more the manifest lists none.

## An item's attack or defense

`0026fa00` (item definition, item object, stat) sums, over the stat entries of the instance's grid
(`00286ce0`), `00281a20`: the stat's curve at **level + (quality + the grid's level bonus) / 10**, times the
entry's weight. Level is the i32 at item `+0x18` and quality the i16 at `+0x20` (inventory item member 2,
`0x80801711 {i32 level, i32, i16 quality}`); the second i32 takes the level's place when `0x14D0` returns 1,
which it never does in this build. A stat's row in the stat table (root `+0x448`, 16 bytes `{u32 hash, u32,
i64 relative}`) points to its curves: an integer table `{level, value}` (attack and defense: 0→3, 1→5, 20→100,
40→200, 45→250, 50→300, 60→400, 70→500, 80→600) and before it the float table that turns the quality sum into
levels (-100→-10, 250→25). Without a grid the function returns 0. Bungie.net's `itemLevel` and `qualityLevel`
are these two fields: its level 60 items show 400.

Checked in the game with `D1_TRACE_LEVEL=1`, which logs each item's `0026fa00` result and, once in orbit, the
Light the client totals over the equipment the way `00265c50` does (`equipment_stat_total` with the Light
stat): the imported Hunter's nine weapons and armour pieces each give 400, two of them from level 50 with
quality 100, and the total is 400, the Light Bungie.net reports for her.

## An item's other stats, and its rolls

The same function gives every stat of an instance (`backend/src/item_stats.rs` is its Rust form):

- The grid iterator (`00282790`) visits the nodes whose byte is not 0. A node that advances step by step (no
  roll pointer, or fewer than two steps) gives every activated step; a random pick gives only the picked one.
  The variant is `00284240`: for a node with one step and a roll byte, `roll byte % variants`; otherwise the
  last variant of the node's first step.
- Each stat entry of the visited variants that names the stat adds one term (`00281a20`), with the weight
  `minimum + (maximum - minimum) * roll byte / 255` when the entry names a roll byte, else the minimum.
- The definition's own stats (`+0x50`) each add a term with weight 1.
- A term is `int(fixed * weight)` when the entry has a fixed value. Otherwise it is `int(curve * share *
  weight)`: the stat's curve as above, and for a stat whose table row has its byte `+4` set, the share of the
  item's equipment slot. The shares are the third list of the stat's curves (`+0x20`, 4 bytes `{u8, i8
  equipment slot row, i16 weight}`): the slot's weight over the sum of all of them. Every term is cut to a
  whole number on its own.

Intellect, Discipline and Strength (stat rows 5 to 7) reach 516 from level 54 on and are split 9 : 8 : 12 : 11
: 5 : 5 : 10 over helmet, gauntlets, chest, legs, class item, ghost and artifact. A level 60 gauntlet whose
grid gives Discipline between 0.5 and 1 of its share therefore shows `int(516 * 8 / 60 * weight)`, 34 to 68.

**Rolls.** Bungie.net reports an instance's stats but not its roll bytes. `item_stats::solve` takes, for each
roll byte a visited stat entry reads, the byte (among those that give the nodes their reported variants) for
which the client's own value is the reported one. All 21 armour pieces, ghosts, class items and artifacts of
the saved account reproduce their reported Intellect, Discipline and Strength exactly, and every weapon and
armour piece its attack or defense. A weapon's other stats (impact, range, ...) on Bungie.net come through a
display table and are not compared; no weapon stat of the saved account reads a roll byte.

Checked in the game the same way (`D1_TRACE_LEVEL=1` also logs the client's own Intellect, Discipline and
Strength over the equipment): the Hunter's totals are 213, 314 and 198 and the Warlock's 79, 323 and 303, the
numbers Bungie.net reports for them.

## Equipment slots and what an item needs to be equipped

The equipment slot list is root `+0x1b8` (tag `80a5e231`, definitions manager `+0x100` and, by row, `+0x3d0`):
17 rows of 0x38 bytes `{u32 bucket hash, u8, u8 item slot code, 2 bytes, unlock expression at +0x08, a second
at +0x18}`. Rows 6 to 8 (the weapons) need flags 2503, 2504 and 2502, row 16 (the artifact) needs 4998 and
2566; the other rows have no expression, and no row has a second one.

The can-equip check (`00269a50`) fails an item when its slot's expression does not hold (reason bit 0x20) or
when one of its own requirement lists does not (`0028ea60`, bit 4; each list is an unlock expression, the
`requirements` column of `items.tsv`). `0x260A00` keeps a mask of the slots that passed, and
`equipment_stat_total` skips the others, so an item that fails is neither worn nor counted.

An imported account gets these flags from its items: Bungie.net reports an item as equipped, so the slot's and
the item's expressions held on Bungie's servers. Where such an expression is only flags joined by "and", each
flag is set, with the character if the client stores it there, with the account if it stores it there, and
not at all if it stores it nowhere (class and weapon type flags are derived). For the saved account that is
the artifact slot (4998), the equipped emblems (2120) and emotes (3263, 3265) and a subclass (2480); before,
the artifact, emblem and emote failed the check and the artifact's stats were missing from the totals.
`D1_TRACE_EQUIP=1` logs each check.

## The Director's nodes

The Director's node lists are the destination tags (class `808017ae`) that the 14 rows of root `+0x38` (tag
`80a5e221`, 0x18-byte rows `{u32 destination hash, 12 bytes, u32 tag}`) name: 381 nodes in all. A destination
tag holds its nodes as a TagArray at `+0x08`, 0x28 bytes each: `{u32 node hash, TagArray of activities at +0x08,
TagArray of states at +0x18}`. An activity entry is 0x18 bytes `{u32 node hash, u32 activity index (a row of
the activity table, root +0x48), TagArray}`; a state entry is 0x18 bytes `{i8 state, TagArray unlock expression
at +0x08}`. `00264360` gives a node's state: from the last entry back, the first whose expression is empty or
holds; none gives 0. The Director (`0058fd40`) shows a node from state 3 on; 0 hides it and 2 shows it locked.
Many story nodes end in state 4 once the activity's completion flag is set (`{4: flag}`), and some in 4
unconditionally, so 4 is not only "completed". `D1_TRACE_DIRECTOR=1` logs each node with its hash, its
activities and its states. The destination tags are not extracted to the repository yet.

An activity's completion flag is in Bungie's manifest (`completion_flag`, a flag hash). The flag storage rows
(`{u32 hash, i16 flag index}`, "Unlock flag storage" below) give its index: every one of the 564 is a character
flag (the character list at `+0x28`), and they are the flags the nodes' expressions test.

**The Tower's node** (`6796a864`) reads `{2:} {4: 3137} {4: 131} {0: 3532} {0: 3554} {0: 3828 and not 3819}`: open once the
reveal of the Traveler (activity 165) is completed, hidden while Cayde's Stash is (3828) and Hangar Stakes (229) is not.
Bungie.net does not report the prologue (164), the reveal or Hangar Stakes, so an imported character past the prologue is
given the first two, and the third with Cayde's Stash (`rewards::finish_unreported`; at import, and for accounts imported
before, when their characters are read). That these were complete is our reading of what the character has done since (B0377).

## The wire schema

Investment messages (BAP 10/11) and the server objects pushed to the client are bitstreams written from the
engine's own type descriptors (`backend/src/invest.rs` says how each field kind is written).
`tools/packages/wire_schema.py` generates `analysis/ps4-0133/investment/wire_schema.json` from two sources:

- **Messages:** the investment message table, tag `80a5e37a` (root `+0x588`). A TagArray at `+0x18` holds 101
  rows of 0x40 bytes: `{u32 hash, 12 bytes, u32 message id, u32 request type, u32 response type, ...}`.
- **Types:** every type descriptor in the executable. Each is the class word `0x8080010a`, then a header
  `{i64 member count, u32 type id, u32 size, u32, u32, u32 array length, u32}`, then 0x28-byte members:
  - `+0x00` offset;
  - `+0x10` kind;
  - `+0x11` presence bit;
  - `+0x14` nested type;
  - `+0x18` bias. For a nested type, 1 means a variable element count, which in all 118 cases is the struct's
    first member;
  - `+0x1c` bits;
  - `+0x20` a third parameter.

  The record before a descriptor, `{u32 hash, u32, u32 parent type, u32 size}` after a u64 length, gives the
  type's hash.

That gives 101 messages and 5,123 types. They replace `backend/data/investment_schema.json`, which had been
dumped from a running client with gdb and merged with an earlier scan. The two agree exactly on every message
and on all 4,120 types the old file laid out. The old file also had 17 "opaque" types with a hash and no layout;
nothing refers to them except as typed values, which read no bits for them either way. It did not have 1,003 of
the generated types. The old file also held the object manager's 19 family slots. The backend never read them,
and the executable keeps them only as code and per-type pools (each pool's size is the slot type's size times
its maximum count), so they are not generated. The tools workflow regenerates the schema from the executable and
requires it byte-identical.

Three types that layouts name have no descriptor in the executable (`8080018d`, `808014b8`, `808014eb`). The
schema lists them as opaque, with no members, so the backend can encode every row that names them (it refused
any type missing from the schema, and the sensor rows name these three).

## Unlock flag storage

Which unlock flags the server stores, and where: tag `80a5ffcc` (root `+0x528`). Its three TagArrays hold 8-byte
rows `{u32 hash, i16 flag index, i16}`:

| TagArray | read by (definitions manager vtable) | slots | where a flag's state is kept |
|---|---|---|---|
| `+0x08` | `+0x290` (`0025f6d0`) | 3,100 | profile `+0x383c` |
| `+0x18` | `+0x298` (`0025f750`) | 274 | profile `+0x5430` |
| `+0x28` | `+0x2a0` (`0025f7d0`) | 2,189 | active character `+0x53c0` |

A row's position in its list is the flag's storage slot. The backend reads the embedded tag. Before, it read
`backend/data/unlock_flag_slots.json`, which had been dumped from a running client; the two lists agree entry for
entry.

**Unlock counters** are kept likewise: tag `80a5ffce` (root `+0x548`), rows of the same form. Its second list (`+0x18`, slot
`+0x2c8` -> `0025fc30`, 190 counters) gives each one's place in the active character's member 12 (`+0x5dc0`, 1,024 i32;
`0028bc60`, scope 7).

## Quests

A quest line is an item whose definition has a block at `+0x40`: its steps (`{i32 value, u32 item index}`), the unlock counter that
holds the value of the step the character is at, and the flag of a line that was declined or abandoned. The step's item is
carried in the Quests section (37). A vendor's conversations are the list at `+0x38` of its definition: a condition, and
answers that name a reward bundle each (a table retail clients do not have). The client sends the answer as `0x388` `0x808019EE {i8
vendor, i16 conversation, i16 answer, i32 sale}`. `tools/packages/quests.py` writes both (`quests.tsv`, 130 lines;
`quest_offers.tsv`, the 107 conversations that are up while a line's counter is 0).

An item with goals (a step, a bounty) has them at `+0x20`: rows of the objective table (`80a5ffbf`: `+4` the counter, `+0x20` how
many), `+0x14` whether all are needed or one, `+0x15` whether it goes by itself when they are met (steps) or is handed in (bounties). The
counters are the item's own: member 7 of its object (`0x80801732`, 8 x i32). The rewards it shows are six `{u16 item, i32 amount}` behind
the class word `0x80801908`. Every bounty states its amounts; most steps state 0. The bundles that are paid (`+0x10`, `+0x12`) index the
table retail clients do not have.

`quests.py` also writes `quest_talks.tsv` (333 conversations that end a step: up while its line's counter is at the step and its
goal's is 0) and `quest_items.tsv` (1,083 items: goals and rewards). The client has only a goal's text, so what one counts is read from
Bungie's manifest: `level`, `activity`, `salvage`, `equip`, `bounty`; `-` is one the backend cannot see.

The backend (`backend/src/quests.rs`) does what the client's own copy of the server's routine does (`0026ea60`, `0026ebf0`,
`0026ef30`). While a step's goals are met, the step goes, its rewards come, the counter takes the next step's value and its item comes;
after the last the counter stays. A bounty with its goals met is handed in by its action (`0x192`); any other item with goals is given up
by it, and the Abandoned Quest Kiosk (vendor 34) then sells a quest's step for nothing (inferred from its conditions).

- Rewards paid: those shown. **Placeholders**: the amounts where 0 is stated, and which gear "Armor Upgrade" or "Legendary Weapon" is.
- 428 of 642 steps can be done, and 26 of 130 lines from first to last (a test runs them). Of 403 bounties, 79; of the 77 Vanguard
  bounties, 57.
- Not seen: Crucible goals, patrols, public events, a fireteam's kills together, damage taken, days passing.

**The first start's setup.** The account's client state (`0x80801716`, sent by the client as request 0x2bd and stored) holds its preferences
(`0x808017D6`). Their flag at +0x10 says the setup (screen bounds, brightness) is done; an account without them gets the client's own first
values with the flag set (`account_client_state`, B0391).

**Kills.** The body of a kill's incident is `0x80803021` (`0x80803023`, with two more names, when an enemy killed an enemy: nobody is paid): a header (the place, the bubble, the damage type: 1 Void, 2 Arc, 3 Solar), the
killer, the victim, up to 9 that helped, and three lists of tags: of the damage, the killer, the victim. A tag is the FNV-1 hash of a
word (some words are not known; those of the weapon types are named by us). A scout rifle's kill of a Dreg: scout rifle, primary, `direct hunter female human` / `hunter female human` / `dreg` and one unnamed. All
225 tags are in `80aacb82`, 91 with a name found. `1864` and the like in the chain after `kill` are kinds of kill, each with a
rule over those tags in the incident registry (`81656598`). `tools/packages/kill_rules.py` reads the ones quests need from there
(`kill_tags.tsv`). Seen in runs: Arc, Solar, grenade, scout rifle, primary, Dreg, Vandal. Void's number, `fusion_rifle` and `special` are inferred.

An item's marks are the inventory row's member 4 (`0x808016E0` `+0x18`): 1 locked, 2 tracked. The client sets them with `0x196`
`0x80801A03 {item, i32 marks}`; a locked item is not dismantled.

## Activities

The activity table is tag `80a63a73` (root `+0x48`, class `80801915`): a TagArray at `+0x08` of 653 rows of 16
bytes, `{u32 activity hash, u32, i64 relative -> definition}`. A definition is 0x100 bytes: `+0x58` a relative
string, the scenario name; `+0x88` the activity type tag; `+0xa4` the activity type, the FNV-1 hash of its name (`story` is
`648999f4`; the client's activity-type rules table, `003dd170`, is keyed by it). A row's position
is the client's activity index (the one the host startup request carries).

The client loads a scenario by name through the packages' named-tag tables: the plain tag (class `808008ba`, 72
bytes) of that name, whose `+0x40` is the file hash of its `:scenario_client` tag. That tag holds the private
instance checksum at `+0x0c`, the public one at `+0x10` (the client picks by its activity client kind,
`00299b00`) and the bubble TagArray at `+0x48` (its count must equal the instance's bubble count). The named
entry `<name>:scenario_client` is not used: a named table can name a tag of another package or generation (13
of the 1,114 named tags do), and the child link is what the plain tag states.

`tools/packages/package_index.py` writes `analysis/ps4-0133/packages/`: the current patch file of each of the
408 packages (language-neutral and English; other languages are left out; the three start-up packages are the
`_unp4_` files the executable names, their id read from the header) and every named tag of their tables.
It reads only each package's header and named table, so it runs against R2 in seconds; nothing needs to scan the
packages for a name again. `tools/packages/activity_table.py` reads the activity table and, through that index,
the 330 plain and scenario client tags (286 KB, committed under `analysis/ps4-0133/activities/tags/` with their
sha256 in `index.tsv`), and writes `activities.tsv`: 653 activities, 529 with a scenario.

The `start_region` column is the slice set named after the scenario's first phase. The scenario client's `+0x58`
is its phases (8-byte entries `{u32 name hash, u32}`), and each bubble entry (0x18 bytes, `{u32 name hash, i64
count, i64 rel}`) holds 0x3c-byte slice sets, named at `+4`, with a u32 at `+0x0c` that is 1 for a public set
(`public_regions`: the sets the client logs as `PUBnn.nn`). A region is `bubble * 8 + slice set`. The prologue's
first phase, `cosmo_m0_phase00_highway_intro`, names the highway bubble's (14) set 1, region 113. The
`capture_start` column is where Bungie's own host started the activity, taken from D1 Reimagined's table of its
live-server captures (`third_party/`, rows whose source is a capture; [related-projects.md](related-projects.md)).
All 24 activities that have both columns agree, so the first-phase rule is what the live host did; the test checks
it. Activities with no phases (patrols, the Tower) have only the capture: the Cosmodrome patrol starts in public
region 56 (the Steppes), the Tower in 24.

The backend sends the start region in the instance message (`@0x54`) and the membership region table
(`Scenario::mission_start` in `ah.rs`). One stand-in remains: a private phase set such as 113 has no spawn points,
because there the live host played the phase's cinematic through its sensor rows
([activity-host-sensors.md](activity-host-sensors.md)), which our host does not send yet. Until it does, such an
activity starts in its bubble's base set (the prologue: 112, the highway among the cars). Both take a package
directory or the R2 URL prefix (range requests: only the blocks holding the tags are fetched). CI regenerates
`activities.tsv` from the committed tags byte for byte, checks its hashes against the 653 of Bungie's manifest,
and reads the tags and the package headers back from R2.

Four gen-0 patrol names (`cosmo_patrols_1`, `moon_patrols_1`, `venus_patrols_1`, `mars_patrols_1`, indices
8-11) have no plain tag in 01.33: the client cannot load them (the patrols it uses are `patrol_deltas_com01` and
the like). The backend used to read `backend/data/activities.json`, written by a tool that is in neither repo;
it gave those four the tags of an older package generation, and `mercury_social` (40, 162) the scenario of
`ambient_mercury`. Every other value agrees.

## Reading packages

`tools/packages/` reads Tiger v24 packages (docs/tiger-package-format.md): `tiger.py` (patch generations,
SHA-1 of every stored block, entries across blocks), `oodle.py` (blocks decoded with the executable's own
statically linked Oodle LZ decoder, `0126c8c0` / `0126ca00`, as d1-native does) and `eboot.py` (the pinned
executable mapped at `0x800000000` with its relative relocations applied and only libc's memory functions
bound). No separate Oodle runtime is needed. Tests: `tools/packages/test_packages.py`, CI `tools.yml`.

## Buying, wearing, dismantling

`backend/src/trade.rs`; the requests and their effects are D1 Reimagined's findings with this game on a PS4.

| request | body | what the backend does |
|---|---|---|
| `0x385` (901) | `0x80801777 {i8 vendor, i16 sale, i64 the client's time}` | takes the price, gives the item |
| `0x193` (403) | `0x80801942 {i64 instance}` | wears it; what was in the slot goes back to the inventory |
| `0x194` (404) | `0x8080189A {i64 instance}` | takes it off; refused for weapons, armour, the subclass and the Ghost |
| `0x192` (402) | `0x80801767 {{bool instanced, i64 instance, i16 item index}, i32 action}` | dismantles it, if its action is "shard"; decodes an engram; without an instance, uses one of the stack |

Each is answered, then the profile and the peer view are pushed. What is refused is answered alike (no failure status is known) and changes nothing.

- **The sales** are the client's: a vendor definition's list at `+0x28`, 0x70 bytes each (`tools/packages/vendor_sales.py` -> `vendor_sales.tsv`, 8,773
  sales of 124 vendors): item `+0x3c`, quantity `+0x40`, price list `+0x18`, level `+0x28`. The unlock expressions at the
  start of a sale are left to the client. The level is what the item is sold at; `+0x38` replaces the character level it needs. A price is taken from the item's own section (account's or character's), as `0026d6e0` counts it.
- **Packages:** a sale of something performed on receipt (action `+0x49`) gives what its reward list names. 8,477 of the 8,773 sales are made. **Not made:** those whose
  contents were the server's own (bounty rewards, faction donations and rank packages, some boxes and special engrams): the client does not name them.
- **What a dismantle leaves** was the server's own: the amounts are from D1 Reimagined's capture of the live game (one to three items of each kind);
  an exotic gives the one shard it is known for, a common item nothing.
- Left: turning in bounties (`0026ef30`), selling (`0x387`), refunds (`0x389`), what a vendor offers this week (every
  sale in the list can be bought, the client greys out some).

**Using an item** (`0026ebf0`, its checks `0026e690`): the action block at definition `+0x08`: seconds `+0x00`, unlock expression `+0x08`, costs `+0x18`, rewards
`+0x28`, name `+0x38`, item given `+0x42`, progression `+0x44`, timer `+0x46`, used up `+0x47`, whole stack `+0x48`, performed on receipt `+0x49`
(`tools/packages/item_actions.py` -> `item_uses.tsv`, 907 items).

- **Timers:** 64 x i64 in the active character (`+0x6DC0`, member 13): when each runs out, in the server's time. A synthesis is refused while its own runs (timer 0, five
  minutes) and gives an item that starts a second one (1 to 3, ten seconds).
- **The effect:** root `+0x118`, second list, names a perk for each timer. `00288500` lists up to eight running ones whose perk the game simulates. The server
  has to send that list in the loadout (member 7, `+0x6E8`: {i8 timer, i64 until}); with the active character's timers alone the menu counts down and no ammo comes.
- **An engram** (action "decode"): what came out was the server's choice and is lost. Ours takes gear of the engram's slot, tier and class, near the character's level,
  each as likely. **It is a stand-in**, not the live game's odds.

**An item's level** (`0026e3d0`, which also makes a vendor's preview): definition `+0x30` leads to {level `+0x00`, quality `+0x08`, a rule
`+0x0c` for the character level it needs: step, add, most, fixed} (`tools/packages/item_actions.py` -> `item_levels.tsv`). The level given with a sale
or a drop replaces the definition's. The needed level is `fixed`, or the level down to a multiple of `step`, plus `add`, at most `most` (`00270820`).

**A character's stats** (`item_stats::character_stats`): the stat table's rows of kind (`+0x04`) 0 and 1. Kind 1 is the sum over the worn items. Kind 0, Light, is
an average: each item times its slot's weight, over the weights of the slots that are open. They come to Bungie.net's numbers for the three imported characters.
The client is told them in the loadout (member 12) and the active character (member 17).

**A new character** wears its class's first armour and mark, bond or cloak, the Generalist Shell and an emblem (`gear::STARTING_GEAR`), and has the flags its
creation record names (`+0xe8`, tag `80a63a74`: one of 0xb0 bytes for each class and race).
