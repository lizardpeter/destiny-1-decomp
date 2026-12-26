# Verification: faithful reconstruction, native replay, enhanced overrides

The method follows `lizardpeter/black-ops-2-decomp`. The closest match is its Store build, which is tested
natively (`tests/replay/`) rather than under an emulator. Destiny's code is x86-64 and d1-native already
runs it natively, so the same approach fits.

## Where things go

| Path | What |
|---|---|
| `include/` | Shared declarations: `d1/image.h` (the image base, globals, calls to the original, the registry) and the engine's structures with named fields (`engine/input/input_globals.h`, ...) |
| `src/` | The faithful reconstruction, mirroring Bungie's tree (`src/evil/shared/engine/source/...`, docs/source-tree.md): original behaviour, quirks and bugs included |
| `enhanced/` | Same layout as `src/`. A function defined here replaces the faithful one in the enhanced build. Each one is a row in `records/patches.tsv` |
| `tests/replay/` | Native replay tests: the original and the reconstruction side by side |
| `records/functions.tsv` | Status of each reconstructed function and the test that proves it |

## How a function is reconstructed

1. **Read it.** Use the disassembly (`analysis/ps4-0133/disasm/`) and the pseudocode (`analysis/ps4-0133/pseudocode/`). The disassembly decides where they disagree.
2. **Write it in `src/`.** Use the original's prototype and the game's calling convention (`D1_GAME_ABI`). Follow it with `D1_FAITHFUL(<va>, name)`.
   - Read structures through named fields, laid out at the original offsets and checked by `static_assert`. Pad what isn't known; don't invent names for it. Raw offsets are only for structures that have no layout yet, and say so where they're used.
   - Globals are where the game keeps them (`image_global`).
   - Functions not yet reconstructed are called at their original address (`game_function`). So are reconstructed ones, so an enhanced override reaches every caller.
3. **File what you reproduce.** Anything odd that the faithful code keeps (a missing check, a limit, a busy wait) gets a row in `records/bugs.tsv` in the same change, and a comment at the code that points to it.
4. **Name it.** Add a row to `records/names.tsv` with method, evidence and confidence. A name with no symbol behind it starts its note with `name made up`. There are no symbols for this build, so that's every name so far.
5. **Test it** (below), then record `matches` in `records/functions.tsv` with the test.
6. **Integrate it.** d1-native links every `src/` file. At start-up it puts each registered function in place of the original at its address (`install_reconstructed`, `native/src/hooks.cpp`; the log says how many). After the game has been built, launched and played with it, the record moves to `integrated`.

## Native replay (`tests/replay/`)

- `replay.py` maps the pinned `eboot.bin` (SHA-256 checked) at d1-native's base `0x800000000`, with its loadable segments at their addresses.
  - It builds the `src/` file under test together with the test's probe (`<unit>_probe.cpp`) into a shared library.
  - The flags are the ones d1-native uses for the reconstruction, including `-ffp-contract=off`.
- Original functions are called at base + va. The game's convention is System V, which is the host's own on Linux.
- The reconstruction reads the game's globals in the mapped image, so both sides run on the same memory. Each case sets the state, runs one side and records:
  - the return value, at the prototype's width
  - every byte of the state the function can touch

  It then puts the state back and runs the other side. Everything must be identical.
- Only the segments are mapped, with no relocations or imports. A function that reaches an import or an absolute pointer in data needs its callees hooked by the probe.
- `verify_<unit>.py` declares `FUNCTIONS` and `main(eboot)`. `run.py <eboot> --check-records` runs them all, writes `build/replay-results.tsv`, and fails if a record claims `matches` or `integrated` for a function no passing test covers.
- CI: `.github/workflows/replay.yml` fetches the original (`tools/fetch_originals.py`) and runs it. A record can't cite a test that CI doesn't run.
- Sony's `libc.prx` (pinned in `target.toml`, fetched beside the eboot) is mapped too for tests of the C library functions d1-native implements itself (`replay.map_libc`, at `0x910000000`): its own relative relocations applied, its stack-guard slot pointed at the test's guard, and any import it reaches (such as `__error`) pointed at the probe. `verify_libc_stdlib.py` runs libc.prx's rand, qsort, strcasecmp, case tables and integer conversions beside `native/src/pc_libc_stdlib.h`; `verify_libc_printf.py` runs libc.prx's vsnprintf and `_Xp_*` beside `native/src/pc_libc_printf.cpp`; `verify_libc_strtod.py` its strtod, `_Stod`, double `_Xp_*` and `_Dscale` beside `native/src/pc_libc_strtod.cpp`. These are not the executable's functions, so they declare no records.
- A test must be able to fail. When a harness or unit is new, check that a deliberate change in the reconstruction fails it. For example, `verify_input_keyboard_mouse.py` fails with one modifier pair wrong.

### Focused engine replays

Each command below runs one suite against the pinned executable from the repository root.
The standard replay job discovers every suite automatically.

```sh
python3 tests/replay/verify_input_pad.py "$eboot"
python3 tests/replay/verify_memory_blocks.py "$eboot"
python3 tests/replay/verify_vector_geometry.py "$eboot"
```

- The pad tests cover both buffers, all four slots, every connection mask and overlapping light-bar writes.
  They compare the full input and pad state after each call.
- The pool tests exercise both allocation interfaces from an empty pool and after a slot is freed.
  Index-heap tests cover both header sizes and compare the entire arena.
- Geometry tests compare the returned bits, including all four lanes for vector results, and check that
  the input bytes are unchanged. They include subnormals, signed zero, infinities and NaNs.

The list, bitstream and stack tests share `index_list_probe.cpp`. The sparse bitset suite uses the original
list operations to isolate the page logic. The bitstream suite checks the entire descriptor
and buffer as the cursor and width each range from zero to 64. The case conversion tests
repeat callers after installing both reconstructed wide-character mappings.

The memory and input tests isolate external calls with deterministic stand-ins and compare
the arguments, order and state at those calls. The math suites compare floating-point bits
and include alias cases where outputs occupy the same memory as inputs. Treat the individual
suite result as evidence only for the functions listed in its `FUNCTIONS` table.

### Shared code and call boundaries

`verify_constant_initializers.py` covers one math initializer emitted at many addresses.
It adjusts only the twenty RIP-relative displacements and checks the full 321-byte body
of each entry against `000790d0`. It executes every original entry against the same C++
implementation with both uniform and mixed guard states. The reference also covers all
1,024 guard combinations. The status table counts executable addresses, so those rows
represent one recovered algorithm.

`verify_tagged_stack.py` compares complete buffers before mixing original and rebuilt
operations on one stack. Four threads push, then four threads pop. The test checks the
generation, the count and the identity of every node. It keeps node storage alive for
both phases and does not test concurrent reclamation.

`verify_ring_buffer.py` checks both directions of a wrapped transfer, including copy
arguments and the untouched parts of the arena. The file submission, device and ring
tests use controlled callbacks for queue operations and I/O. They establish the state
transitions and call order for the covered inputs. They do not measure disk throughput
or demonstrate that the game boots.

### Synchronization, dispatch and numerical edge cases

`verify_sync_handles.py` covers the six synchronization tables, including activation and
reverse teardown. It uses test-owned memory for the thread-relative fields. The queue
callbacks can replace the manager during a flush, so the replay checks which object
receives each write. `verify_sync_records.py` logs dependency order and tests both
success and failure of the platform operations without blocking on a real mutex or event.

The file request and memory pool dispatch suites use the original switch tables in the
mapped executable. The file tests record retries, callback order and transferred bytes.
The allocation tests compare named fields and surrounding storage through moves,
compaction and exhaustion. The geometry suites also compare signed zeros and NaN bits
where floating-point operations have more than one possible NaN result.

## Faithful and enhanced

The enhanced build is the default d1-native (`D1_ENHANCED=ON`). It links `enhanced/` over `src/`: for an address defined in both, the enhanced definition is installed. `-DD1_ENHANCED=OFF` links the faithful code alone, to check that it compiles; it does not run in d1-native, whose memory and renderer are the overrides.

A function in `enhanced/` uses `D1_ENHANCED(<va>, name)` and has a row in `records/patches.tsv`. Its test checks the intended change, and checks that everything else still matches the faithful function.

The hooks and byte patches already in `native/src/hooks.cpp` are changes to game code with no faithful source behind them yet. They're listed in `records/patches.tsv`, and each one moves to `enhanced/` as the decomp reaches its function.

## What counts as done

- `matches` needs a passing replay test in CI.
- `integrated` also needs the game built, launched and played with the function installed. Say what was played, and what wasn't tested.
