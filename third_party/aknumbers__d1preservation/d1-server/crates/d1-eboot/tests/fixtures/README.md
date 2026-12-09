# Golden fixtures

**These files were produced by the PYTHON tools, before the port.** They are the "known result"
half of ATLAS §4.4d:

> **A new tool is not evidence until it reproduces a KNOWN result.** …Before trusting a new decoder,
> scanner or report, run it against data whose answer you already know. A tool that has never
> printed a known-correct answer has not been tested; it has only been run.

| file | produced by | pins |
|---|---|---|
| `walk-80801803-account.txt` | `capture-rig/eboot-descriptors.py --tag 0x80801803` | the **account** schema tree, incl. field `[3] @+0x068 LEAF 64 bits` - the profile SOID that opened the character gate (§26.76) |
| `walk-80801825-inv503-response.txt` | `… --tag 0x80801825` | the **message-503 response** schema: 968-byte struct, 5 fields, last field `@+0x18 + 944 == 968` - the cross-check that confirms the `marker-8` rule |
| `walk-80801954-character.txt` | `… --tag 0x80801954` | the **character** schema and its five child tags in order |
| `message-catalogue-full.txt` | `capture-rig/message-catalogue.py` (no flags, 2026-08-11) | the ENTIRE catalogue run: controls, 63 envelope classes, 33+13 policies, schema records, 101 investment ids, d1-bap cross-check. `catalogue.rs` must reproduce it byte-for-byte |
| `state-machine-table.txt` | `capture-rig/state-machine.py` (no flags, 2026-08-11) | the full 35-rung world-controller ladder: rung, state, and all six vtable slots per handler. `ladder.rs` must reproduce it byte-for-byte |
| `state-machine-handlers.json` | `capture-rig/state-machine.py --json` (2026-08-11) | the machine-readable ladder - the exact shape `d1-trace dash/ladder.rs` deserializes (`class`/`short`/`rung`/`state` + slots). `ladder.rs::to_json_py` must reproduce it byte-for-byte, `print()` newline included |

Regenerate only with a reason, and never to make a failing test pass - a wrong pinned control is
worse than none, because the failure gets "fixed" by editing the constant (ATLAS §6.1).
