# File async device

The engine reads package data through a device at `01ac4be0` (names made up; the binary's strings are
`FILE ASYNC IO` for its thread, `EV:FileAsyncWorkReady` for its event, `File async compressed read buffers`,
`file async decompress block` and `file async hash block`). Structure: `include/engine/io/file_async.h`.

- Requests are queued on the device's pending list (+0x300). The streaming module's multi-block reads go
  there through `00083e30`.
- The `FILE ASYNC IO` thread (its loop runs `0007d580`, then waits on its event) serves the
  device once per pass with `00081cd0` (`file_async_service_slots`). That function sweeps the slot ring
  (`00081d20`) and moves pending requests into free slots (`00082140`), until the ring is full or nothing
  is pending.
- Each of the four slots reads one block (state 1 issue, 2 reading). It then takes one of the device's
  compressed read buffers and runs the decompress and hash jobs (state 3, `00081800`), completes its
  requests (4), and finishes (5). A finished slot is retired only when it is the ring's head. There are
  two read buffers for the four slots. The hash is SHA-1 ([block-hash.md](block-hash.md)).
- The thread wakes on its event: file operation completions (`000802e0`), job completions, and new
  requests from some callers. The reads and their completions are the engine's platform file layer, which
  on the PC calls the PC file device directly (P0077, [native-platform-inventory.md](native-platform-inventory.md#files-and-io)). Releasing a read buffer does not wake it.

## B0208: a slot left waiting for a free buffer

The sweep visits the ring once, from its head. If the head slot finds no buffer free, it waits in state 3.
Slots behind it can then finish in the same sweep and put their buffers back, but the sweep never returns
to the head. If those were the last slots in flight, no event ever comes. The reads behind the ring never
issue, and the boot flow waits for them forever: at the title screen, or at `bootflow:bootload`.

It needs the head to finish reading last. Native FIOS completes host reads in parallel, so completions
arrive out of order. The console reads in order from one disk, which makes this rare there.

Evidence, four stalled boots (Linux, lavapipe), the device dumped with gdb:
- The ring is full. The head slot is in state 3 with no buffer, the other three slots are in state 5, and
  both read buffers are free in the pool.
- The pending list holds 80-540 requests, no file operation is in flight (`01ac4f34` = 0), and the
  thread waits on its event.
- Calling `00082a70` (the thread's wake) once from gdb in a stalled process let the boot continue to the
  character screen.

## P0037

The enhanced `00081cd0` runs the faithful sweep and fill. Then, while a slot waits for a read buffer and
one is free, it sweeps again. A sweep in which none of the waiting slots moves on (the sweep stops before
them, as on a paused device) ends the retry.

Tests:
- `tests/replay/verify_file_async.py`: the faithful function against the original, over 5,000 modelled
  devices.
- `tests/replay/verify_file_async_enhanced.py`: the enhanced loop is the original exactly when it makes no
  extra sweep. It never ends with a slot waiting while a buffer is free (paused sweeps excepted). The
  original does end that way in about 800 of the 5,000 cases.
- Both tests fail on a deliberate change.

Game: before the fix, about 1 boot in 3 stalled (3 of 8, 1 of 4 and 1 of 2 in the last batches traced).
With P0037, 12 boots of 12 reached the character screen (Earth patrol launch, Linux, lavapipe, frontend at
the commit that adds this file).
