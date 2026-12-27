# Native platform inventory: memory, IO, threads, libc

The renderer is one boundary. The other is the console platform the engine calls: Sony's libc, the
kernel (memory, threads, time, files) and the system services. The runtime loads the retail eboot and
no Sony module (`libc.prx` is not loaded since 2026-12-23), and answers the eboot's Sony imports. "Native" has the same meaning here
as in AGENTS.md ("Native only"): the engine's own call sites call PC APIs directly (faithful function
in `src/`, an `enhanced/` override calling the PC API); nothing pretends to be the console underneath.
An import that is reimplemented with the console's semantics (fake physical memory, Sony error codes,
Sony handle tables) is an emulation layer, however thin, and is counted as such.

## Where each import goes now (Earth patrol run, `imports:` log line)

| | relocations | what it is |
|---|---|---|
| native C and C++ runtime | 3,252 | everything the executable imports as `libc`, none of it from `libc.prx`: see "libc and the C++ runtime". 2,633 rows are type_info vtables, 487 pure-virtual slots |
| retired | 536 | imports whose only callers are replaced (or, for the 15 of the locks, whose every call is pointed elsewhere: P0123; `__tls_get_addr` and seven Gnm shader calls that nothing live makes), bound to entries that stop the game with the import's name: the sceLibcMspace* API (P0066), the kernel's direct-memory, virtual-range and memory-query calls (P0063, P0066, P0072), its clock and thread-naming calls (P0075, P0076), nine FIOS and three temporary-storage imports of the engine's platform file layer (P0077), the kernel's write, lseek, truncate and rmdir of the descriptor file API (P0079), the eight scePad imports of the gamepad module (P0081), Wwise's six sceAudioOut and eleven sceAjm imports (P0085), video out's two colour calls (P0088), eleven of the system software's: four message dialog, five system service, common dialog, and sceGnmSubmitDone, whose last caller was the crash screen (P0095), the keyboard dialog's five (P0096), one of the trophy library's (P0097), 24 of the sign-in's (P0101, P0105), all of AppContent and PlayGo (P0104), the core dump's and the exception handlers' (P0108), the sockets: 14 of POSIX's and 27 of libSceNet's (P0103, P0107), and all that only NP Toolkit, the store and the console's screens used: 171, among them all of NpMatching2, NpScore, NpTus, NpTrophy, NpUtility, NpWebApi and NpCommerce (P0102, P0106), web requests (P0109, P0110), the last 13 of FIOS, Havok's (P0111), the kernel's files, semaphores, event flags, threads and clocks (P0113 to P0120) |

Nothing else is left: no import has a stand-in, a stub or a placeholder, and the port has no way to register one. An import that nothing
on the PC answers stops the start (`link_all`, runtime.cpp).

Relocations into libc.prx over time: 3,223 before the allocator step (P0066); 3,204 after it; 2,707 after the C++ ABI and math entries; 2,692 after rand, qsort, the conversions, the string formatters and strtod; 0 now.

## Memory

The engine's memory is the PC's own: no console direct memory, physical offsets or virtual queries remain.

| engine function | what it does | now |
|---|---|---|
| `00002450` user_malloc_init (and 2510 / 2550-2670: finalize, malloc, free, calloc, realloc, memalign, posix_memalign, reallocalign, stats, usable size) | the SDK's malloc replacement: 64 MB of direct memory mapped, handed to Sony's `sceLibcMspaceCreate`; Sony's libc copies these into its allocator table, so every `malloc` / `new` inside libc.prx lands here | **native** (P0066): decompiled (src/.../memory/user_malloc.cpp), overridden to the PC heap (mimalloc, host_heap.h); the executable's own malloc / free / memalign / new / delete imports go to the same heap; no direct memory or mspace |
| `000b4780` region_reserve / `000b4630` region_commit, `01279200` page_alloc / `01279290` page_free | the engine's named virtual-range arenas, committed in chunks, and its page allocator | **native** (P0063): host reservations committed with the host's commit call; pages host allocations |
| `00058490` memory_report_refresh, `002aec30` crc32_lanes_update_checked, `002aed70` hash_update_checked | the sign-on report's memory figures (segment sizes, mapped bytes), and the readable-range checks before content is hashed | **native** (P0072): the host's readable query (VirtualQuery on Windows, the process's mappings on Linux) and its committed bytes |

With these, nothing in the executable calls the console's direct-memory, virtual-range or memory-query
imports: the 8 of them (`sceKernelGetDirectMemorySize`, `AllocateDirectMemory`, `MapDirectMemory`,
`ReleaseDirectMemory`, `ReserveVirtualRange`, `SetVirtualRangeName`, `VirtualQuery`,
`QueryMemoryProtection`) are retired (bound to an entry that stops with the import's name; runtime.cpp
retires an import only when every caller has an override) and their emulation is deleted, with the
"physical" backing store and its mapping views in os_*.cpp. The render setup's two
10 MB guard buffers (`007ebc40` / `007eced0`) use the PC's page protection (P0119), and the memory manager's locks and the heap
of small blocks (`000b3820`..`000b6b70`) the PC's mutexes. Still there: the mapping table the renderer's translator tracks.

The executable's own memory is protected as it was on the console and wasn't in the port: after everything has been installed, its
code and constants, and the hooks' stubs, can't be written, and its data can't be run (`seal_code`, hooks.cpp). A stray write is a crash
report that names the writer.

## Audio

Wwise (statically linked, 00ebxxxx..00f2xxxx) mixes everything in software and decodes its own Vorbis. Its output end
is on the PC audio device (P0085, `pc_audio.h`, `native_audio.cpp`, `audio_device.h`):

| function | console | now |
|---|---|---|
| `00f034a0` / `00f034e0` sound_engine_start / stop | registers the ATRAC9 codec and starts the hardware decoder (sceAjm) | neither: no sound uses it |
| `00f036f0` sink_create, `00f03960` sink_open, `00f03af0` sink_close | a sceAudioOut port, always mixed in 7.1 for the system to fold down | a stream in the device's own layout: Wwise pans for stereo, 5.1 or 7.1 itself |
| `00f03550` audio_frame | runs the decoder's jobs, the mixer, then blocks in sceAudioOutOutputs | the mixer, the frame written to its stream, then a wait until the device needs the next |

- **Codecs.** Every bank of the 01.33 packages (8,869) was read: all 96,929 sounds and the 5,648 music tracks with a
  source are Vorbis (codec 4), none ATRAC9 (12). Of 39,801 streamed files 2,197 were sampled: all Vorbis. The ATRAC9
  voices (`00f03c50`, vtable `01a0b0e0`) are reached only through the codec's registration, so the sceAjm imports they
  call are retired with it.
- **Speaker order.** The mixer writes 7.1 as L R C LFE, back L R, side L R (`00f135e0`; the default speaker angles in
  `00eed100` show mask bits 0x600 are the sides). The former port had back and side swapped.
- **Device.** Windows: WASAPI directly (`audio_wasapi.cpp`): shared mode, event-driven, the thread under MMCSS. The
  device gets the shortest period its driver has (IAudioClient3; 2.7 ms at best, 10 ms is usual), which Windows gives only at the
  device's own rate: one that isn't at 48 kHz has the game's mix brought to its rate here (`pc_resample.h`, 0.4 to 0.7 ms of
  delay). A device that refuses gets the system's converter at the default period. The stream moves when the default device changes. Elsewhere: SDL.
- **Delay** (`audio_schedule.h`). A sound the game starts is in Wwise's next frame, from its front. A frame is 256 samples (5.3 ms;
  P0144, `wwise/frame_size.h`); on the console 1024, a constant in 25 of Wwise's functions. It is begun as late as it can be: the
  device takes its periods at even times, so the time it will come up short is known, and the mix starts that much earlier: the
  slowest mix of late, the usual one for each frame more that the period still needs, and 3 ms, more after the output ran dry. The device's own buffer
  is kept at two periods, and at one (never under 5 ms) once its thread has been punctual for ten seconds; a late wake puts it back
  for good. From the game's call to the device's end of its buffer, on average: 22 ms with the usual 10 ms period (it was 46), 12 ms
  with 2.7 ms (it was 24), by `pc-audio-test`'s simulation. 2.7 ms of either is the wait for the next frame.
- **Its threads** (P0115, P0116). Two in the game: the audio thread ("AK::EventManager", `00f03290`) and one I/O thread
  ("AK::IOThread", `00f27f10`). They, the audio thread's command queue and the I/O thread's wake-ups are host threads, mutexes and
  condition variables held in Wwise's own objects; its clock is the time-stamp counter. The bank manager's thread
  ("AK::BankManager", `00ef2da0`..`00ef3480`, `00f0bd10`..`00f0c270`) is never made: the settings' switch (`018fb904`) is 0.
- The mutex lock and unlock inlined at 313 and 368 places in 238 functions, the mutexes made and destroyed by about 25 functions
  and the condition variable of its playing callbacks are the PC's, called directly (P0123). Its files are read through the engine's file queue (`00083c40`), not by itself.

## Jobs

The engine cuts a frame's work into jobs and hands them to worker threads (`000faac0`..`001005c0`, include/engine/platform/jobs.h).
P0143: the ready jobs, the free slots and the sleeping workers are the PC's (native/src/job_queues.h), called at the engine's own
queueing, taking, waiting and finishing functions. Not left: the lock-free queues with 10,000 tries, the eight semaphores with their wake
flags, the 1 ms polls, waits that spin.

| | the console's | now |
|---|---|---|
| a job is queued | all eight workers are woken | one that may run it |
| a worker without work | looks again every millisecond | sleeps until it is called |
| a thread waits for a job | tries without end | runs others, or sleeps until it is done |
| workers for ordinary jobs | 3 | 5 with six or more hardware threads (4 with five, 3 below) |

Still the engine's: the table of 511 slots, the lists of jobs that wait for others (`000ff370`, `000ff610`), what a job is made of. Six workers
for ordinary jobs is the most its tables by worker number hold: six graphics devices (`007e33e0`) and six threads in Havok's job queue
(`00c33310`); physics has 12, cloth 16. `job_run_pending` (`000fb860`) still tries again at once in the 12 places that wait for something else
than a job.

## Stalls

The game watched its own main loop and stopped itself after 20 s without a tick (`0092a3d0`, docs/findings-log.md,
2026-12-22). P0092: it logs the stall, the jobs running and its length, and goes on.

The engine's own stop (`009489d0`) runs to its end since P0095: see Services.

## libc and the C++ runtime

The game's C and C++ library is native code; `libc.prx` is not loaded, and a `libc` import without a native
function stops the start (runtime.cpp, `native_c_runtime`). Sony's library is Dinkumware's plus libcxxrt's C++
ABI, and the game's code was compiled against its headers, so its inline code also calls the library's internals.

| part | file | checked against libc.prx's own code |
|---|---|---|
| memory and string leaves, math | pc_libc_leaf.h, pc_libc_math.h | tests/pc_libc_*_test |
| rand, qsort, case tables, integer conversions | pc_libc_stdlib.h | verify_libc_stdlib.py |
| string formatters; text to double | pc_libc_printf.cpp; pc_libc_strtod.cpp | verify_libc_printf.py; verify_libc_strtod.py |
| streams: fopen..fgetc, printf, perror, puts, the standard streams | pc_libc_stdio.cpp | verify_libc_stdio.py: 12,000 sequences of 60 calls: results, errno, file contents, console text |
| sscanf; swprintf / vswprintf (16-bit); gmtime, localtime, ctime, asctime | pc_libc_scanf.cpp, pc_libc_wprintf.cpp, pc_libc_text.cpp | verify_libc_text.py: 1,200,000 scans, 1,400,000 formats, 400,000 times |
| the heap: malloc, new and their kin | host_heap.h (P0066) | - |
| exceptions, unwinding, RTTI, Dinkumware's throw helpers | pc_cxx_runtime.cpp | verify_cxx_runtime.py (below) |
| guards, pure virtual, terminate, `__udivti3` | pc_cxxabi.cpp | tests/pc_cxxabi_test |
| atexit, exit, main's return, setjmp / longjmp | pc_libc_process.cpp | tests/pc_libc_process_test |

**Exceptions** use an unwinder of our own for the executable's frames, the same code on Linux and Windows. The
host's cannot do it: on Windows it walks SEH tables and never reads `.eh_frame`. It finds a function through the
executable's `.eh_frame_hdr` (54,533 functions), runs its CFA program, reads its exception table and installs the
handler's context. All of the executable's 55 throw sites throw an `int`; 33 functions have an exception table, with
`catch (...)`, cleanups and `throw (int)` only. The code is mostly Sony's JSON library, which throws when its heap
fails. Checked: 161,175 rows of the unwind table against readelf; 975 runs of the JSON library with every allocation
failing in turn, beside libc.prx's runtime: the same throws, handlers, results and heap bytes. An exception that
reaches a frame that is not the executable's (a host function, a replaced function) stops the game as uncaught,
with its type and stack in the log.

**Streams** are on the PC file device, so mounts and their rules are the engine's. `std::cout` / `std::cerr` are
only passed by address (00294c59, 00294c67) to NP Toolkit, whose start (as far as traced) does not read them: objects without a vtable, so
a use would fault.

**Local time** is the PC's. The console's library asks the system for its current offset and applies it to every
date (B0232); the port does the same with the PC's. Before, the kernel shim answered 0 and the game saw UTC.

Kept oddities: B0232 (one offset for all dates), B0233 (sscanf's wide conversions).

The functions that are the library's own behaviour rather than C's (the generator rand draws from, the order
qsort leaves equal elements in, strcasecmp's -1 / 0 / 1, the integer conversions' quirks, B0213) are ported
from libc.prx's code and checked against it, not taken from the host: hosts differ from it and from each
other (glibc's strtol takes a 0b prefix, libc.prx's does not). strtod and `_Stod` are libc.prx's `_Stodx` ported whole
(pc_libc_strtod.cpp: `_Stopfx`, `_Stoflt`, `_Stoxflt`, `_Dtento`, the double helpers and the double-based
`_Xp_*`), because it is not correctly rounded and a host strtod differs from it (B0219: 61 of 100,000
shortest forms of random doubles read back differently, about half of the halfway values round the other
way). tests/replay/verify_libc_strtod.py runs libc.prx's strtod and `_Stod` beside it on 800,000 generated
numerals and its `_Xp_*` and `_Dscale` on 400,000 cases each (mutation-checked). Kept: B0216 (`_Xp_getw`
reads a fourth place nothing writes, stale stack on the console, zero here), B0217 ("-nan" reads as +NaN),
B0218 (hex overflow sets no ERANGE).

The string formatters (snprintf 25 callers, vsnprintf 11, sprintf) are libc.prx's `_Printf` engine ported
whole (pc_libc_printf.cpp: `_Printf`, `_Putfld`, `_Puttxt`, `_Litob`, `_Ldtob`, `_Genld`, the 80-bit helpers,
the `_Xp_*` extended-precision arithmetic, the C locale's UTF-8 conversions), because the host's formatter
differs from it: Dinkumware generates about 22 exact digits and then zeros, rounds halves up, prints %p without
0x and a null %s as "0" (`(null)` on glibc), converts %lc / %ls as 16-bit UTF-8, and ends the output at an
invalid multibyte character in the format with errno 86. tests/replay/verify_libc_printf.py runs libc.prx's
vsnprintf beside it on 2,000,000 generated formats and va_lists, and its `_Xp_*` on 400,000 operation
sequences (mutation-checked). Its oddities are kept: B0214 (a format ending in '%' reads past its terminator),
B0215 (an unnormal long double formats from stale digits). The HLE printf family (a reimplementation over the
host's snprintf) is deleted.

## Threads, synchronisation, time

One implementation of the PC's threads, semaphores and event flags (host_sync.cpp). The engine's own platform
threading is on it (P0075): its semaphores (`000f51c0`..`000f5280`), events (`000f5a80`..`000f5c00`) and
threads (`000f7680`..`000f7e70`: create, the start trampoline, resume, join, destroy, current thread and id,
name, priority, core, yield, sleep) are decompiled (src/.../engine/platform/thread.cpp) and overridden: the
engine's objects hold host handles, made and used at the engine's calls with no console attribute object,
priority call or kernel result code. The locks that middleware takes inline (below) are the
same objects, so a lock passed between the two is the same thing. Destroyed semaphores and event flags are
freed, refused while a thread waits (the console's EBUSY), instead of every one being kept alive.

The engine's clocks and mutex wrappers are on the PC's too (P0076): the time-stamp counter is the CPU's own,
the counter the executable's hundreds of inline RDTSC / RDTSCP sites read (scope timers, Oodle's at 012899b0),
with its frequency from CPUID leaf 0x15 or measured once against the OS's monotonic clock with bracketed samples
(`os_tsc.h`). An OS clock with its own rate would disagree with every inline site. One middleware block
(00c390c0 / 00c390d0) pairs its RDTSCP with the console's fixed 1.596 GHz instead; it runs at the host
counter's rate and goes with that library (clock_ticks, clock_frequency, clock_ms with 528 callers,
wall_clock_us), and its mutex slots hold HostMutex objects (000f3030..000f30d0, the global lock 000b2a50 /
000b2a60).

Oodle's platform layer is on the PC's (P0113, src and enhanced/external_libraries/oodle/): its mutexes, the work manager's lock,
events, threads and clocks (`01275730`..`012760b0`) hold and use host_sync.h's objects, and its file table (`01a11840`:
`01274dd0`..`012756d0`) the PC file device. The engine starts Oodle (`0006bb90`) with no worker thread and no file thread and without
a log, and decompresses on its own threads: so a start makes mutexes and an event, and a decode of good data (`0126ca00`) makes no
platform call at all. Threads, waits and files are there for a library asked to do more than the game asks. DemonWare's semaphore
(`012aa440`..`012aa4e0`, P0114), on which its web request's thread sleeps, is the PC's too.

The middleware's threads, from the platform layer each library brings (P0117, P0118):

| library | what it made on the console | now |
|---|---|---|
| DemonWare (`0123f440`..`0123f7f0`, `0123ea60`, `012aa440`) | a thread per name looked up and per HTTP worker: no name, the console's default stack (its 32 KB were ignored), 700, any core | "DemonWare", 512 KB |
| CRIWARE (`00e59150`.., `00ffe380`..) | five "CriDelegate" threads for the movie decoder: 16 KB, priority and cores from the player's configuration, set again with each picture | host threads, no cores |
| Wwise (`0121db90`, P0115) | "AK::EventManager" (the mixer) and "AK::IOThread": priority 256, the highest; "AK::BankManager": 700; 64 KB; the first and the banks' on cores 4 and 5 (`007c3de0`) | host threads, no cores |
| Havok (`010137b0`, `00c40900`.., `0021aa20`..`0021ba20`) | no threads: locks and semaphores for the engine's own | host mutexes and semaphores |
| NP Toolkit's results (`00fd7db0`..`00fd83b0`) | five locks and condition variables made at start, never used | none |

Nothing goes by the console's names for a thread or a lock any more. Middleware's locks are inlined in some 300 functions, most of
Wwise's (238) and 54 of Havok's (`00c35xxx`..`00c3dxxx` and the cloth), which stay original code: when the game is loaded, each of the
1,120 calls and jumps to a mutex or condition variable of the console's becomes a direct call of the PC's (P0123, `lock_sites.cpp`;
the table is `tools/lock_sites.py`'s, checked against the executable's bytes). A mutex's kind is fixed at the call that makes it, where
the code sets it in plain sight; the console's attribute objects are gone. The results those calls give are 0 or -1: nobody in the
code looks at more. The game's 45 thread_local
variables are thread_locals of this program (P0122, `game_tls.h`): on Linux the original's 2,542 accesses run as they are, on the
offsets a linker would have given them; on Windows, whose threads have no such pointer in FS, each reads one of the system's own
thread slots instead. The compiler's stack guard is random at every start, and a smashed stack goes to the crash report.

## Files and IO

The engine reads and writes files through two layers. Its generic file layer (`0007c4xx`..`0007f6xx`, the
"FILE ASYNC IO" device's requests, [file-async.md](file-async.md)) keeps requests in a pool and drives a
platform layer (`000802e0`..`00080a30`): open, close, delete, asynchronous positional reads and writes with
a completion, size, and the platform's status turned into the engine's error enum.

That platform layer is on the PC's own (P0077, `enhanced/.../engine/io/file_platform.cpp`):
- Its calls go to the PC file device (`native/src/file_device.h`): host files behind the bounded worker
  queue, with paths in the engine's own vocabulary (`/app0`, `/temp0`, `/data`) resolved under the game
  folder (read only) and the data folder.
- A file handle is the device's file id, an operation its operation id, and an open mode the host's
  read / write / create / truncate.
- The status a request keeps is the host's: 0, a negated POSIX errno, end of file for a short read, or
  operation-not-taken. `file_error` gives each the engine error the console's chain gave for the same host
  condition.
- The generic layer's read, write and delete (`0007ee40`, `0007f280`, `0007f3e0`) make up FIOS's bad-handle
  status themselves, so they are replaced too. Two more generic functions (`0007c600`, `0007c730`) compare a
  status with FIOS's end-of-file code, but only after `file_read_short` returned false, which a PC
  end-of-file status never allows: they run unchanged.
- Reads go straight into the engine's read buffer, which the engine keeps until the completion: no staging
  copy, no guest mapping checks.
- The temporary-storage mount (`0008a1a0`) is `/temp0` in the data folder; formatting empties it.

Retired with it: nine FIOS imports of the executable (OpGetActualCount, OpDelete, Initialize, Terminate,
DeleteSync, FHPread, FHPwrite, DirectoryDeleteSync, FHGetSize) and three app-content imports (the
temporary-data mount, unmount and free space). The FIOS shim's read, write, operation, size and
initialization entries and the temporary-data HLE are deleted.

The engine's descriptor file API (`0008c900`..`0008d140`: open, read, write, gets, puts, seek, tell,
sync, stat-based size / time / exists, unlink, truncate, rename, mkdir, rmdir, copy), used by its storage
layer (`0008a`..`0008b`), is on the PC file device too (P0079): descriptors are the device's file ids (they
stay inside this API), opens are host options, stats the device's instead of FreeBSD's layout, and errno isn't
set, since no live code reads it (the console stored a kernel status there, B0226). Retired with it: sceKernelWrite, Lseek, Truncate, Rmdir (the executable's; libc.prx imports its own).

The engine's directory walker (`0008d4b0` / `0008d680` / `0008d710`) and its storage-root helpers
(`000870a0`..`000877d0`) are too (P0080): a walk's level is a device directory read one entry at a time,
where the console kept a kernel descriptor and parsed FreeBSD dirents from a buffer sized by st_blksize; the
storage root is temporary storage (the console used the game folder when its mode was 0777, a development
kit, and looked for a /host/ share).

Havok's file system, its directory listing and its stream reader and writer (`00c37590`..`00c379c0`, `00c3e790`..`00c3ebc0`, P0111)
are on the device too, so nothing imports FIOS any more. The game never uses them: Havok's file system object (`*0291f100`) is made
at start and freed at the end, and no code reads the pointer to ask it for a file.

Nothing calls the console's file functions any more (Oodle's file layer `01274dd0`..`012756d0`: P0113).

## Services

Video out, user service, the rest of the system service, NP (PSN), dialogs, trophies, net, http and
SSL. Input is native at the engine's level: the keyboard and mouse (native_input, P0019-P0022) and the
controller, whose gamepad module (`000ada40`..`000ae390`) and boot-time button check (`0008a040`) read the
PC controller device (`pc_controller.h`, P0081; the eight scePad imports retired, the pad HLE deleted).
Video out is the Vulkan presentation: the engine's device setup, flip wait, frame end, shutdown (P0040-P0042) and
brightness (P0088) call the presenter, and none of its imports is answered any more.

System software (P0095, `native_system.h`): the language, the player's name, the per-frame status, sessions to join,
the messages the engine leaves to the system, and the end of the game's own stop come from the PC.

Installed content (P0104, `engine/platform/downloadable_content.h`): the game folder has the whole game, it isn't the
trial, and there are no add-ons of a console store; the containers left are the game's own downloads, folders under
`data/download0`. The start loads no module and crashes are the port's (P0108, `program_start.h`). `sceSysmodule*` is
retired.

Who plays (P0101, P0105, `native_identity.h`): the engine's signed-in users (`002467a0` and around it) take the player's
name from the settings and are online when there is a server to play on. Their rights are written when they come online:
no online state, online id, request, job or subscription check. The sign-on's token is written at `002a6a00`, where the
engine used to have DemonWare's auth client fetch an authorization code from the console and trade it for a token over
HTTPS; the backend reads the same name from it. The sign-in screen (`0079f850`) has no console sign-in to offer.

Fireteam sessions, friends, presence (P0102, P0106; `native_sessions.h`, `native_friends.h`): kept by the port's backend,
which the engine's own functions ask directly, on a thread that isn't the game's. NP Toolkit (`00294bb0`) is never
started, so its 128 MB, its thread and the console libraries that only it used are gone. There is no store and no console
screen of a profile; joining a friend works.

Invitations (P0121, `native_invitations.h`): the contact menu's invite goes to the backend (`backend/src/invitations.rs`),
which keeps it for two minutes. The invited player's game asks every 5 s while in orbit or in the world, and shows it over
the frame for 30 s: F6 or the D-pad held up joins, F7 or the D-pad held down refuses. The game gets every key and button as
ever. Accepting asks the backend whether the invitation still stands, then hands the engine the console's own event.

Text entry (P0096): the engine's text boxes (`026536a0`, one at a time) open a window with a text field
(`os_win_text.cpp`); on Linux, where only tests run, `D1_TEXT_TEST` is the text typed.

Network (P0103, `pc_socket.h`; P0107, `pc_network.h`): the engine's transport and backend connections and DemonWare hold
the PC's own sockets (Winsock on Windows) and call them directly; whether there is a network, this PC's address and the
number its machine id is made from are the PC's too. DemonWare's start (`002eaae0`) and a crash
report's header (`0009c3d0`) take the PC's address (P0120).

Web requests (P0109, `pc_http.h`; P0110): DemonWare's HTTP wrapper, which carries its own sign-in and all of the engine's requests
(the sign-on, the content manifest, downloads, uploads), holds a PC request: plain HTTP/1.1 over `pc_socket.h` to the backend.
libSceHttp and libSceSsl are gone, and so is `hle_http.cpp`.

Trophies (P0097, `native_trophies.h`): the engine's own part (`002f1110`, `002f2230`) decides when; its four jobs keep
them in `data/trophies/<account>.txt` and show a new one over the frame (`gfx/display_notice.h`). The other trophy
imports went with NP Toolkit (P0106). Rarity, progress and a list to look at are not there.

The stats overlay (F3, `stats_overlay.h`) shows what the platform side measures: the frames' times and delay
(`frame_latency`, to the GPU's end, not the display's), the mouse's reports, the sound output's buffer (the wait for
the mixer's next frame, 5.3 ms at most, comes before it).

No service is answered behind the console's imports any more.

## Order

1. Memory (done): the arenas and page allocator (P0063), the user heap (P0066), the memory checks (P0072);
   the direct-memory and memory-query emulation deleted.
2. libc.prx removed (done): the C and C++ runtime is native, no Sony module is loaded.
3. Threads, locks, events and clocks: the engine's (P0075, P0076) and the middleware's (P0113 to P0119) are done. The locks
   inlined in Wwise and Havok (P0123); the thread_locals (P0122): done.
4. Files: the engine's platform file layer (P0077), descriptor file API (P0079), directory walker and
   storage roots (P0080) on the PC file device (done), the add-on content and PlayGo (P0104), the
   middleware's (P0111, P0113): done.
5. Services, one at a time: input (done: keyboard and mouse P0019-P0022, the controller P0081)
   and audio (P0085); video out (P0088); the system software (P0095) text entry (P0096) and trophies (P0097); voice chat (P0098); who plays (P0101, P0105); sockets (P0103, P0107); sessions, friends and NP Toolkit (P0102, P0106); invitations (P0121); web requests (P0109, P0110). Done.

Each step was measured by the `imports:` line, the platform's equivalent of the renderer's translation ratchet: 0 stand-ins since 2026-12-23.
