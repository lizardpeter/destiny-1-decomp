# Native platform inventory: memory, IO, threads, libc

The renderer is one boundary. The other is the console platform the engine calls: Sony's libc, the
kernel (memory, threads, time, files) and the system services. Today the runtime loads the retail
eboot and Sony's `libc.prx`, and answers the eboot's Sony imports. "Native" has the same meaning here
as in AGENTS.md ("Native only"): the engine's own call sites call PC APIs directly (faithful function
in `src/`, an `enhanced/` override calling the PC API); nothing pretends to be the console underneath.
An import that is reimplemented with the console's semantics (fake physical memory, Sony error codes,
Sony handle tables) is an emulation layer, however thin, and is counted as such.

## Where each import goes now (Earth patrol run, `imports:` log line)

| | relocations | what it is |
|---|---|---|
| Sony `libc.prx`, loaded and executed | 2,692 | the C and C++ runtime: stdio, the C library's other functions, Dinkumware STL internals, the C++ exception ABI and RTTI (the type_info vtables: 2,633 of the rows) |
| native libc leaves | 60 | memcpy, strlen, ..., math, time, Dinkumware's math internals `_FSin`, `_Sin`, `_FLog`, `_Log`, `_FDtest`; and with libc.prx's own behaviour, checked against its code (pc_libc_stdlib.h, tests/replay/verify_libc_stdlib.py): rand / srand, qsort, strcasecmp, the case tables `_Getptolower` / `_Getptoupper`, strtol / `_Stoll` / `_Stoul` / `_Stoull`; snprintf / sprintf / vsnprintf, Dinkumware's formatter ported whole (pc_libc_printf.cpp, tests/replay/verify_libc_printf.py); strtod / `_Stod`, `_Stodx` ported whole (pc_libc_strtod.cpp, tests/replay/verify_libc_strtod.py) |
| native heap | 7 | malloc, free, memalign, new, new[], delete, delete[] (the PC heap, host_heap.h) |
| native C++ ABI | 491 | `__cxa_pure_virtual` (487 vtable slots), the static-initialisation guards (libc.prx's guard layout), `std::terminate`, `__udivti3` (pc_cxxabi.cpp) |
| retired | 372 | imports whose only callers are replaced, bound to entries that stop the game with the import's name: the sceLibcMspace* API (P0066), the kernel's direct-memory, virtual-range and memory-query calls (P0063, P0066, P0072), its clock and thread-naming calls (P0075, P0076), nine FIOS and three temporary-storage imports of the engine's platform file layer (P0077), the kernel's write, lseek, truncate and rmdir of the descriptor file API (P0079), the eight scePad imports of the gamepad module (P0081), Wwise's six sceAudioOut and eleven sceAjm imports (P0085), video out's two colour calls (P0088), eleven of the system software's: four message dialog, five system service, common dialog, and sceGnmSubmitDone, whose last caller was the crash screen (P0095), the keyboard dialog's five (P0096), one of the trophy library's (P0097), 24 of the sign-in's (P0101, P0105), all of AppContent and PlayGo (P0104), the core dump's and the exception handlers' (P0108), the sockets: 14 of POSIX's and 27 of libSceNet's (P0103, P0107), and all that only NP Toolkit, the store and the console's screens used: 171, among them all of NpMatching2, NpScore, NpTus, NpTrophy, NpUtility, NpWebApi and NpCommerce (P0102, P0106) |
| HLE (Sony APIs reimplemented) | 205 | libkernel (memory: flexible memory, mprotect, mmap for libc.prx; pthreads, semaphores, event flags, equeues, files, time), Gnm driver, user service, net, http, NP, dialogs, ... |
| logging stubs | 15 | the profile's other calls, ... |
| FIOS (file IO) | 21 | the middleware's and libc.prx's FIOS calls (17 imports), on the PC file device (`file_device.h`); the engine's own file layer calls the device directly (P0077) |

Before the allocator step (P0066): 3,223 into libc.prx; after it, 3,204; after the C++ ABI and math entries, 2,707; after rand, qsort and the conversions, 2,697; after the string formatters, 2,694; after strtod and `_Stod`, 2,692.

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
"physical" backing store and its mapping views in os_*.cpp. Still emulated: `sceKernelMprotect` (the render
setup's two read-only guard buffers, 007ebc40 / 007eced0) and the flexible memory, `mmap` and `munmap`
libc.prx asks for; and the mapping table the renderer's translator tracks.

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
- **Device.** Windows: WASAPI directly (`audio_wasapi.cpp`): shared mode, event-driven, the thread under MMCSS. A 48 kHz
  device gets the shortest period its driver has (IAudioClient3; 2.7 ms at best, 10 ms is usual), any other the
  system's converter at the default period. The stream moves when the default device changes. Elsewhere: SDL.
- **Delay**, from mix to device: what is kept ahead (the device's period and 256 samples, more only after the output
  ran dry, `pc_audio_mix.h`), up to one 1024-sample frame, and two device periods. With a 2.7 ms period 13 to 35 ms;
  with 10 ms, 35 to 57 ms. It was about 64 ms before the device's own.
- **What is left of it** is the mixer's frame, 1024 samples (21.3 ms), a constant compiled into about 25 of Wwise's
  functions (the mixer, resamplers, pipeline buffers). A shorter one means replacing those.
- Still console calls in Wwise: its locks, threads and clock (through the imports), its file reads.
- Voice chat (P0098, `native_voice.h`): the engine's voice functions (`00b48280`..`00b49c00`) use the PC's microphone
  and headset and Opus themselves; the ports, their thread (`00b4a430`) and libSceVoice are gone from the enhanced build
  (`hle_audio.cpp` is the faithful build's). In the engine's network packets
  the voice part is the PC's: 48 kHz at 64 kbit/s, with every packet (`voice_queue.h`, `00b4be30`..`00b4c260`, `00b0ace0`).

## Stalls

The game watched its own main loop and stopped itself after 20 s without a tick (`0092a3d0`, docs/findings-log.md,
2026-12-22). P0092: it logs the stall, the jobs running and its length, and goes on.

The engine's own stop (`009489d0`) runs to its end since P0095: see Services.

## libc and the C++ runtime

Sony's libc is the Dinkumware C/C++ library plus the Itanium C++ ABI, the same ABI the host's
libc++abi uses on Linux and with llvm-mingw on Windows. The game's code was compiled against
Dinkumware headers, so its inline STL calls Dinkumware internals (`_Xlength_error`, `_Stoll`,
`_Getptolower`, `std::_Winit`, ...). Native form: `libc.prx` is not loaded; the standard C functions
are the host's; the Dinkumware internals the headers call are small native functions (decompiled from
`libc.prx`, which is game code shipped with the game); RTTI vtables and the exception ABI come from the
host's libc++abi with the eboot's unwind tables registered (`__register_frame`). The allocator family
(malloc, free, calloc, realloc, memalign, posix_memalign, new, delete and the user malloc hooks) moved
in one step (P0066), because a pointer from one allocator must never reach the other's free: the hooks
are the engine's own functions, so libc.prx's internal allocations (stdio buffers, exceptions, locale
data) already land on the PC heap while the rest of libc.prx still runs.

What is still libc.prx's, by the executable's imports (callers in the executable): stdio (printf 82,
perror 80, fprintf / vfprintf / vprintf / puts / fputs, fopen / fclose / fread / fwrite / fseek / ftell / fflush, the
`_Stdin` / `_Stdout` / `_Stderr` objects, `std::cout` / `std::cerr` and `ios_base::Init` 82), sscanf,
swprintf / vswprintf (the console's 16-bit wchar_t), localtime / gmtime /
ctime / asctime (the console's struct tm), setjmp / longjmp, `__cxa_atexit` 358 / atexit / exit and the
start-up entries (`_init_env`, `catchReturnFromMain`), and the C++ exception ABI and RTTI (`__cxa_throw` 23,
`__cxa_allocate_exception` 23, Dinkumware's throw helpers `_Xlength_error` 38 / `_Xbad_alloc` 24 /
`_Xout_of_range` 8, the personality routine, `_Unwind_Resume`, the type_info vtables): those move together
with the eboot's unwind tables registered with the host's unwinder. sscanf (Dinkumware's `_Scanf`) and
swprintf / vswprintf (`_WPrintf`, 16-bit wchar_t) are separate engines, ported on their own.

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
host's snprintf, never bound while libc.prx loads) is deleted.

## Threads, synchronisation, time

One implementation of the PC's threads, semaphores and event flags (host_sync.cpp). The engine's own platform
threading is on it (P0075): its semaphores (`000f51c0`..`000f5280`), events (`000f5a80`..`000f5c00`) and
threads (`000f7680`..`000f7e70`: create, the start trampoline, resume, join, destroy, current thread and id,
name, priority, core, yield, sleep) are decompiled (src/.../engine/platform/thread.cpp) and overridden: the
engine's objects hold host handles, made and used at the engine's calls with no console attribute object,
priority call or kernel result code. The console API the executable's other callers still import
(`scePthread*`, `sceKernel*Sema`, `sceKernel*EventFlag`: the middleware's own wrappers at 00ffe5xx, 0121db90,
01275xxx, 0123f4xx, 00f9xxxx, and code that calls them inline) is a thin shim in hle_pthread.cpp over the
same objects, so a handle passed between the two is the same thing. Destroyed semaphores and event flags are
freed, refused while a thread waits (the console's EBUSY), instead of every one being kept alive.

The engine's clocks and mutex wrappers are on the PC's too (P0076): the time-stamp counter is the CPU's own,
the counter the executable's hundreds of inline RDTSC / RDTSCP sites read (scope timers, Oodle's at 012899b0),
with its frequency from CPUID leaf 0x15 or measured once against the OS's monotonic clock with bracketed samples
(`os_tsc.h`). An OS clock with its own rate would disagree with every inline site. One middleware block
(00c390c0 / 00c390d0) pairs its RDTSCP with the console's fixed 1.596 GHz instead; it runs at the host
counter's rate and goes with that library (clock_ticks, clock_frequency, clock_ms with 528 callers,
wall_clock_us), and its mutex slots hold HostMutex objects (000f3030..000f30d0, the global lock 000b2a50 /
000b2a60). The console API's remaining callers are on the same clock and objects: sceKernelReadTsc /
GetTscFrequency (Oodle), video out's flip status, the scePthreadMutex* shim.

What still calls the console's thread API is middleware compiled into the executable, and it moves with its
library: of the 657 inline mutex lock / unlock sites, 555 are at 00e00000..00ffffff (CRIWARE at 00e5xxxx,
Wwise at 00efxxxx..00f2xxxx, Sony's NP Toolkit at 00f9xxxx..00fbxxxx with its own wrappers 00fd7ec0..00fd83b0)
and 86 in DemonWare (012xxxxx); Oodle (01275xxx) has its own threads, semaphores and mutexes; the engine
itself has 18. Also left: the thread keys, `sceKernelGetProcessTime`, sleeps outside the engine's wrapper,
and the TLS emulation (`pc_guest_tls.h`, the patched `fs:[0]` accesses), which goes with the last of these.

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
stay inside this API), opens are host options, stats the device's instead of FreeBSD's layout, and errno gets
the number the game's C library uses for the host condition (the console stored a kernel status there,
B0226). Retired with it: sceKernelWrite, Lseek, Truncate, Rmdir (the executable's; libc.prx imports its own).

The engine's directory walker (`0008d4b0` / `0008d680` / `0008d710`) and its storage-root helpers
(`000870a0`..`000877d0`) are too (P0080): a walk's level is a device directory read one entry at a time,
where the console kept a kernel descriptor and parsed FreeBSD dirents from a buffer sized by st_blksize; the
storage root is temporary storage (the console used the game folder when its mode was 0777, a development
kit, and looked for a /host/ share). The kernel imports they used are still called by middleware
(`01274dd0`..`01275680`), so none is retired yet.

Still on the console's API:
- **FIOS, 17 imports** (`fios_imports.cpp`, on the same device): the middleware's file layer at
  `00c375d0`..`00c3ebc0` (open, read, write, seek, tell, sync, stat, directories) and libc.prx's stdio
  (8 FIOS imports).
- **The kernel's file calls** (`sceKernelOpen` / `Read` / `Close` / `Stat` / `Getdents` and the rest, HLE):
  NP Toolkit at `00fc69f0` /
  `00fcb5c0`, and a middleware file layer at `01274dd0`..`01275680`.

## Services

Video out, user service, the rest of the system service, NP (PSN), dialogs, trophies, net, http and
SSL. Input is native at the engine's level: the keyboard and mouse (native_input, P0019-P0022) and the
controller, whose gamepad module (`000ada40`..`000ae390`) and boot-time button check (`0008a040`) read the
PC controller device (`pc_controller.h`, P0081; the eight scePad imports retired, the pad HLE deleted).
Video out is the Vulkan presentation: the engine's device setup, flip wait, frame end, shutdown (P0040-P0042) and
brightness (P0088) call the presenter, and none of its imports is answered any more.

System software (P0095, `native_system.h`): the language, the player's name, the per-frame status, sessions to join,
the messages the engine leaves to the system, and the end of the game's own stop come from the PC. Still on the
console's API: `sceUserServiceGetInitialUser` in `002b5930`, which only the store's look-up runs.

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
screen of a profile, and an invitation can't be sent yet (the player is told); joining a friend works.

Text entry (P0096): the engine's text boxes (`026536a0`, one at a time) open a window with a text field
(`os_win_text.cpp`); on Linux, where only tests run, `D1_TEXT_TEST` is the text typed.

Network (P0103, `pc_socket.h`; P0107, `pc_network.h`): the engine's transport and backend connections and DemonWare hold
the PC's own sockets (Winsock on Windows) and call them directly; whether there is a network, this PC's address and the
number its machine id is made from are the PC's too. Left on the console's API: the memory pools of its HTTP library (`01230b30`,
`01230ca0`), sceNetInetPton and sceNetCtlGetInfo in `002eaae0` (DemonWare's start) and `0009c3d0` (a header's address),
and libSceHttp / libSceSsl.

Trophies (P0097, `native_trophies.h`): the engine's own part (`002f1110`, `002f2230`) decides when; its four jobs keep
them in `data/trophies/<account>.txt` and show a new one over the frame (`gfx/display_notice.h`). The other trophy
imports went with NP Toolkit (P0106). Rarity, progress and a list to look at are not there.

The stats overlay (F3, `stats_overlay.h`) shows what the platform side measures: the frames' times and delay
(`frame_latency`, to the GPU's end, not the display's), the mouse's reports, the sound output's buffer (the game's mixer
adds its frame of 21 ms before it).

The rest are HLE or stubs. Native form, per service: the engine's caller decompiled and
given its PC meaning (NP and http: the
project's own backend; dialogs and trophies: none, or PC equivalents).

## Order

1. Memory (done): the arenas and page allocator (P0063), the user heap (P0066), the memory checks (P0072);
   the direct-memory and memory-query emulation deleted.
2. libc.prx removed: allocator family (done, P0066); the C++ ABI entries that need no runtime (guards,
   pure virtual, terminate) and the math internals (done); rand, qsort, strcasecmp, the case tables and
   the integer conversions (done, from libc.prx's code); the string formatters (done, `_Printf` ported);
   strtod (done, `_Stodx` ported); then stdio streams, sscanf, the wide formatters, struct tm, setjmp, atexit, and the C++ exception ABI and RTTI.
3. Threads, locks, events and clocks at the engine's wrappers; TLS emulation deleted.
4. Files: the engine's platform file layer (P0077), descriptor file API (P0079), directory walker and
   storage roots (P0080) on the PC file device (done), the add-on content and PlayGo (P0104, done); then the
   middleware's FIOS and kernel calls with their libraries.
5. Services, one at a time: input (done: keyboard and mouse P0019-P0022, the controller P0081)
   and audio (P0085); video out (P0088); the system software (P0095) text entry (P0096) and trophies (P0097); voice chat (P0098); who plays (P0101, P0105); sockets (P0103, P0107); sessions, friends and NP Toolkit (P0102, P0106); then http.

Each step is measured by the `imports:` line (relocations to libc.prx, HLE, stubs) and the number of
retail modules loaded, the platform's equivalent of the renderer's translation ratchet.
