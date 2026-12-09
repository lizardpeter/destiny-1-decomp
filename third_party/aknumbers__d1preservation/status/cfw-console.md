# CFW console status (console C)

**Jailbroken, contained, FTP up, Destiny 01.29 installed and running. It has already delivered
everything we asked of it.** As of 2026-08-06.

## What's going on

- Firmware **10.01** → jailbroken via **Vue System Backup → GoldHEN 2.4b18**. Survives reboot by
  re-running the exploit (it is not permanent, and doesn't need to be).
- **Contained by topology** - isolated segment, no route out. Verified live:
  `enp194s0` standalone at `10.99.99.1/24`, forward-drop guard armed, `ip_forward=0`.
  It has never had an internet path and must never get one: **an update past 13.00 is
  irreversible.**
- **GoldHEN FTP (2121) decrypts SELF/sprx on read.** This is the whole trick - it made both
  content-gate deliverables a plain FTP pull, and made etaHEN unnecessary.
- Destiny **01.29** installed (merged split PKG) and launching. It reaches the Rise of Iron splash,
  then **Marionberry** - a network error, which is the *correct* contained result. In-game on this
  console needs the private server, not a fix.
- Both sandbox mounts confirmed present right now: `CUSA00219-app0` and
  `CUSA00219-app0-patch0-union`.

## Delivered (the content gate - both halves banked)

| Artifact | Where | Size |
|---|---|---|
| Decrypted game **01.29** (patched union mount) | `dumps/patch-01.29-CUSA00219/` | 1655 files, 49.95 GB |
| Decrypted game **01.00** (base, from disc) | `dumps/base-CUSA00219/` | 261 files, 18.61 GB |
| **26 decrypted `sys_modules`** | `dumps/sys_modules/` | 6.8 MB |
| Console metadata (`param.sfo`, `disc_info`, `np*`) | in each dump's `sce_sys/` + `_console_metadata/` | - |

Every file SHA-256'd into a per-dump `MANIFEST.sha256`. `eboot.bin` and the `.prx` verified
decrypted `\x7fELF … 09` (Orbis ABI).

## Pinned

| | |
|---|---|
| Console | fw **10.01** · MAC `xx:xx:xx:xx:xx:xx` · serial `MB068826550` |
| Network | static **10.99.99.20**/24, gw+DNS `10.99.99.1` (box). DHCP does **not** work here |
| Title | **CUSA00219** (US, `UP0002-CUSA00219_00-DESTINYTHEGAME01`), base 01.00 |
| Procedure | `capture-rig/CFW-DUMP-RUNBOOK.md` - reproducible for console D |

## Standing rules

- **Automatic Downloads off** (System Software Update Files, Application Update Files, Featured
  Content). Re-check after any restore.
- **Never open the GoldHEN cheat menu on Destiny** - it crashes the game. Game-debug must stay
  disabled at the GoldHEN level (not just per-game) for Destiny to reach its menu.
- The union mount **only exists while the game is running.** Don't quit Destiny mid-pull.
- Never point console DNS at a third-party resolver. Ours is fail-closed.

## Next

- [ ] Answer the first CFW experiment: **what does `sceNpGetOnlineId` return** under the fake
      activated account (`1111111111111111`)?
- [ ] Read `/var/log/d1-console-dns.log` - every name Destiny tried to resolve with nowhere to go.
      That list is free protocol intel.
- [ ] Decide whether to keep this console pinned at 01.29 or also stage 01.33 for comparison
- [ ] Build console D from the runbook (second CFW unit) when convenient
- [ ] Later, for the private-server client path: patch the `sceHttpsLoadCert` single CA and the two
      `sceHttpsSetSslCallback` callbacks (real firmware *does* enforce these; the emulator doesn't)
