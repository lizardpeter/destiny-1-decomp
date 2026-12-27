<!-- SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors -->
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# macOS release

The macOS zip is the normal (Windows) release with the Windows-only parts swapped for macOS ones. It is built from a published
release by `make-macos-release.sh`; nobody edits the zip by hand. It mirrors the [Linux release](../linux/LINUX-RELEASE.md).

## What is swapped

| Windows release | macOS zip |
|---|---|
| `Destiny.exe` (launcher) | `Play-macOS.command` (a Terminal menu around `macos/d1-mac.sh`) |
| `bin/pwsh/` | removed |
| `bin/shadPS4/shadPS4.exe` | `bin/macos/shadps4` plus its Vulkan files (`libvulkan*.dylib`, `*.json`), built from [`emulator/`](../emulator/) |
| `bin/servers/*.exe` | `bin/macos/servers/*` (the same six servers, universal arm64 + x86_64) |
| `macos/` | the current runner files (`d1-mac.sh`, `d1-profile.py`, `d1-self-to-elf.py`, `mission1.env`, `README.md`) |
| `SHA256SUMS.txt` | regenerated |

`RELEASE.txt` line 1 stays unchanged. `d1-mac.sh` detects the layout (`<root>/macos/`, `<root>/RELEASE.txt`, `<root>/bin/macos/`)
and then needs no `mac.env` for the source or the emulator: servers and emulator come from `bin/macos/`. A developer who wants
their own build sets `D1_USE_OWN=1`. The macOS emulator is an x86_64 program that runs through Rosetta 2 (the `macos-sdl` job of `emulator.yml`
builds it with `-DCMAKE_OSX_ARCHITECTURES=x86_64`); the servers are universal binaries (arm64 + x86_64, joined with `lipo`).
The Qt launcher of the Linux zip is not shipped: it wraps
`d1-linux.sh`, so the Mac gets a Terminal menu around `d1-mac.sh` instead.

## Which Macs

A Mac with an Apple chip (M1 or newer) and macOS 26 or newer. Intel Macs do not work: the emulator ends at once on one, and its renderer
needs sparse buffers. `d1-mac.sh` refuses such a Mac, and an older macOS, before a start. The servers are still built universal, and CI
checks them on an Intel runner too.

## Dispatching the workflow

1. The emulator side first: the release's emulator commit needs an `emulator-<sha7>` release (or be what `emulator-latest`
   was built from) with `shadps4-d1-macos.zip` (beside `shadps4-d1-linux-appimage.zip`). `emulator.yml` publishes them
   ([docs/RELEASING.md](../docs/RELEASING.md#where-the-emulator-builds-come-from)).
   The zip holds `shadps4`, `libvulkan.dylib`, `libvulkan_kosmickrisp.dylib` and `kosmickrisp_mesa_icd.json` (at its root or in one folder).
2. Actions > macos-release > Run workflow:
   - `release_tag`: the source release whose Windows zip is the base, e.g. `v0.1.12`
   - `emulator_tag`: empty (`emulator-<sha7>` of the base's emulator commit, else `emulator-latest` while it is still that commit), or an explicit tag
   - `upload`: true to attach `ProjectTiger-macos-<version>.zip` and `SHA256SUMS-macos.txt` to the source release (only the last job can write)
3. The run fails if the emulator release is not of the commit the base's `RELEASE.txt` names.

Jobs: `macos-servers-build` (macos-26 for arm64 and macos-15-intel for x86_64, cargo, the six server crates), `macos-servers` (macos-26,
`lipo -create` into one universal binary per server; the artifact `macos-servers`), `macos-zip` (Linux,
assembles with `make-macos-release.sh` from the commit the run started on, so an older base still gets the current `macos/` files),
`macos-smoke` (macos-26 and macos-15-intel, unpacks the zip, checks checksums, architectures and `--help` of the servers), `attach`.

By hand: `macos/make-macos-release.sh --base ProjectTiger-tester-X.zip --servers <dir with the 6 universal servers> --emulator <unpacked emulator zip> --emulator-commit <emulator commit> --out ProjectTiger-macos-X.zip`
(needs GNU `sort -z`, `zip` and `unzip`; `--allow-missing` builds a layout-only skeleton, never publish it).

## Known limits

Not proven on a Mac by CI: the game itself (CI cannot run the x86_64 emulator or Vulkan). Test by hand on one Apple Silicon Mac with a
legitimate dump before publishing: setup, then hosted Orbit. The unsigned program needs `xattr -dr com.apple.quarantine <folder>`.
