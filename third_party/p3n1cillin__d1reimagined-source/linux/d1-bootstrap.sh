#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# d1-bootstrap.sh <launcher.py> [launcher args]: what Play-Linux.sh and Play-macOS.command run, so Play needs nothing installed first.
#   1. Python 3.10+ (the system one, else a pinned python-build-standalone build, SHA-256 checked, kept in the launcher data folder)
#   2. a venv there with the pinned PyQt6 + PyQt6-WebEngine (reused on later starts; rebuilt only when the pins below change)
#   3. Linux only: the system libraries the web engine and the emulator load, installed in one prompt through the distro's package manager
#   4. exec the launcher with the venv's Python
# Knobs: D1_BOOTSTRAP_PBS=1 uses the downloaded Python even if the system has one (a test); D1_BOOTSTRAP_NO_SYSTEM=1 skips step 3.
# Nothing here reads or prints a tester key. A failure in 1-2 returns non-zero (the macOS starter then offers its text menu).
set +x
LAUNCHER="${1:?usage: d1-bootstrap.sh <launcher.py> [args]}"; shift

# ---- pins (never "latest"): change them together, the stamp triggers a reinstall
PYQT_PINS="PyQt6==6.12.1 PyQt6-Qt6==6.12.1 PyQt6-sip==13.13.2 PyQt6-WebEngine==6.140.1 PyQt6-WebEngine-Qt6==6.140.1"
PBS_TAG=20261215; PBS_PY=3.12.16
# from astral-sh/python-build-standalone release $PBS_TAG, file SHA256SUMS (install_only builds)
PBS_SUMS="
8f49cf65aeaf5f9e412ba809c8fd298bdd062e51995dcbe68fc566d70495ead4 aarch64-apple-darwin
71bdb4f0109369e12e46517eaf12b0b665164afa7742845e7bca9344ae66e7ae aarch64-unknown-linux-gnu
b97d29d167d50b9e266b853edfcf8a2ff7923fb063cdf72c7e8f62e4ea9fc2f6 x86_64-apple-darwin
bcf13b51a5db1de95ae4e72498c0d46f14dd79a7fee55b58cb7f4166687b9093 x86_64-unknown-linux-gnu
"

say() { printf 'Project Tiger setup: %s\n' "$*"; }
note() { say "$*"; command -v notify-send >/dev/null 2>&1 && [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] && notify-send "Project Tiger" "$*" 2>/dev/null; true; }
die() { say "$*" >&2; exit 1; }

OS="$(uname -s)"; ARCH="$(uname -m)"; [[ "$ARCH" == arm64 ]] && ARCH=aarch64
case "$OS" in
    Darwin) DATA="$HOME/Library/Application Support/ProjectTiger"; TRIPLE="$ARCH-apple-darwin" ;;
    Linux)  [[ "${XDG_DATA_HOME:-}" == /* ]] || XDG_DATA_HOME="$HOME/.local/share"; DATA="$XDG_DATA_HOME/ProjectTiger"; TRIPLE="$ARCH-unknown-linux-gnu" ;;
    *) die "this starter is for Linux and macOS" ;;
esac
VENV="$DATA/venv"; VPY="$VENV/bin/python"; STAMP="$VENV/.tiger-pins"
mkdir -p "$DATA" || die "cannot create $DATA"

# ---- 3. system libraries (Linux). soname|apt|dnf|pacman|zypper
LIBS='libnspr4.so|libnspr4|nspr|nspr|mozilla-nspr
libnss3.so|libnss3|nss|nss|mozilla-nss
libxkbcommon.so.0|libxkbcommon0|libxkbcommon|libxkbcommon|libxkbcommon0
libxkbcommon-x11.so.0|libxkbcommon-x11-0|libxkbcommon-x11|libxkbcommon-x11|libxkbcommon-x11-0
libvulkan.so.1|libvulkan1|vulkan-loader|vulkan-icd-loader|libvulkan1
libxcb-cursor.so.0|libxcb-cursor0|xcb-util-cursor|xcb-util-cursor|libxcb-cursor0
libxkbfile.so.1|libxkbfile1|libxkbfile|libxkbfile|libxkbfile1
libasound.so.2|libasound2|alsa-lib|alsa-lib|libasound2
libEGL.so.1|libegl1|mesa-libEGL|libglvnd|libEGL1
libfontconfig.so.1|libfontconfig1|fontconfig|fontconfig|libfontconfig1
libXcomposite.so.1|libxcomposite1|libXcomposite|libxcomposite|libXcomposite1
libXdamage.so.1|libxdamage1|libXdamage|libxdamage|libXdamage1
libXrandr.so.2|libxrandr2|libXrandr|libxrandr|libXrandr2
libXtst.so.6|libxtst6|libXtst|libxtst|libXtst6
libxcb-icccm.so.4|libxcb-icccm4|xcb-util-wm|xcb-util-wm|libxcb-icccm4
libxcb-image.so.0|libxcb-image0|xcb-util-image|xcb-util-image|libxcb-image0
libxcb-keysyms.so.1|libxcb-keysyms1|xcb-util-keysyms|xcb-util-keysyms|libxcb-keysyms1
libxcb-render-util.so.0|libxcb-render-util0|xcb-util-renderutil|xcb-util-renderutil|libxcb-render-util0
libxcb-util.so.1|libxcb-util1|xcb-util|xcb-util|libxcb-util1
libxcb-shape.so.0|libxcb-shape0|libxcb|libxcb|libxcb1
libxcb-xkb.so.1|libxcb-xkb1|libxcb|libxcb|libxcb1'

system_libs() {
    local mgr col pkgs="" so a d p z ld cache
    if command -v apt-get >/dev/null 2>&1; then mgr=apt; col=2
    elif command -v dnf >/dev/null 2>&1; then mgr=dnf; col=3
    elif command -v pacman >/dev/null 2>&1; then mgr=pacman; col=4
    elif command -v zypper >/dev/null 2>&1; then mgr=zypper; col=5
    else mgr=""; col=2; fi
    ld="$(command -v ldconfig || echo /sbin/ldconfig)"; cache="$("$ld" -p 2>/dev/null)"
    while IFS='|' read -r so a d p z; do
        printf '%s\n' "$cache" | grep -E "^[[:space:]]*${so//./\\.}[[:space:]].*(x86-64|AArch64)" >/dev/null && continue
        case $col in 2) pkg=$a ;; 3) pkg=$d ;; 4) pkg=$p ;; *) pkg=$z ;; esac
        [[ "$mgr" == apt && "$pkg" == libasound2 ]] && apt-cache show libasound2t64 >/dev/null 2>&1 && pkg=libasound2t64
        case " $pkgs " in *" $pkg "*) ;; *) pkgs="$pkgs $pkg" ;; esac
    done <<< "$LIBS"
    pkgs="${pkgs# }"
    [[ -n "$pkgs" ]] || return 0
    if [[ -z "$mgr" ]]; then
        say "Some system libraries are missing, and this system's package manager is not one this starter knows. Please install: $pkgs (Debian/Ubuntu package names)."
        return 0
    fi
    local pre inst
    case $mgr in
        apt) pre='apt-get update -qq'; inst='apt-get install -y' ;;
        dnf) pre='true'; inst='dnf install -y' ;;
        pacman) pre='true'; inst='pacman -S --needed --noconfirm' ;;
        zypper) pre='true'; inst='zypper --non-interactive install' ;;
    esac
    note "Installing missing system libraries with $mgr: $pkgs"
    local sh="$pre; $inst \"\$@\""
    if [[ "$(id -u)" == 0 ]]; then sh -c "$sh" sh $pkgs
    elif command -v pkexec >/dev/null 2>&1 && [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then pkexec sh -c "$sh" sh $pkgs
    elif command -v sudo >/dev/null 2>&1 && [[ -t 0 ]]; then sudo sh -c "$sh" sh $pkgs
    elif command -v sudo >/dev/null 2>&1 && sudo -n true 2>/dev/null; then sudo -n sh -c "$sh" sh $pkgs
    else false; fi || say "Could not install them here (no permission prompt available). To install by hand: sudo sh -c '$pre; $inst $pkgs'. Continuing."
    return 0
}

# ---- 1. Python
# shortcut: the Qt wheels are pinned by version, not by hash; add --require-hashes with a hashed requirements file when a release needs it.
# (A python3 that cannot run, such as macOS's Xcode stub, or is older than 3.10, fails this check and is skipped.)
good_py() { "$1" -c 'import sys, venv, ensurepip; sys.exit(0 if sys.version_info >= (3, 10) else 1)' >/dev/null 2>&1; }
fetch() { # url file
    if command -v curl >/dev/null 2>&1; then curl -fsSL --retry 3 -o "$2" "$1"
    elif command -v wget >/dev/null 2>&1; then wget -q -O "$2" "$1"
    else return 1; fi
}
sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
pick_python() {
    PY=""
    if [[ "${D1_BOOTSTRAP_PBS:-}" != 1 ]]; then
        for c in python3 python3.13 python3.12 python3.11 python3.10; do
            command -v "$c" >/dev/null 2>&1 || continue
            [[ "$OS" == Darwin && "$(command -v "$c")" == /usr/bin/python3 ]] && ! xcode-select -p >/dev/null 2>&1 && continue   # the stub would open an install prompt
            good_py "$(command -v "$c")" && { PY="$(command -v "$c")"; return; }
        done
    fi
    local dir="$DATA/python-$PBS_PY+$PBS_TAG"
    if [[ ! -x "$dir/python/bin/python3" ]]; then
        local want; want="$(printf '%s\n' "$PBS_SUMS" | awk -v t="$TRIPLE" '$2 == t { print $1 }')"
        [[ -n "$want" ]] || die "no Python 3.10+ here, and no downloadable build for $TRIPLE. Please install Python 3.10 or newer."
        local file="cpython-$PBS_PY+$PBS_TAG-$TRIPLE-install_only.tar.gz" tmp="$DATA/download.tmp"
        say "no Python 3.10+ found: downloading Python $PBS_PY (about 40 MB)..."
        rm -rf "$tmp"; mkdir -p "$tmp"
        fetch "https://github.com/astral-sh/python-build-standalone/releases/download/$PBS_TAG/${file//+/%2B}" "$tmp/$file" || die "the Python download failed (needs curl or wget, and a connection)"
        [[ "$(sha256 "$tmp/$file")" == "$want" ]] || { rm -rf "$tmp"; die "the downloaded Python does not match its pinned SHA-256: not using it"; }
        mkdir "$tmp/unpacked" && tar -xzf "$tmp/$file" -C "$tmp/unpacked" || die "could not unpack Python"
        rm -rf "$dir"; mv "$tmp/unpacked" "$dir" || die "could not install Python"      # moved into place only once it unpacked whole
        rm -rf "$tmp"
    fi
    PY="$dir/python/bin/python3"
    good_py "$PY" || die "the downloaded Python does not run on this system"
}

# ---- 2. the venv
export APPIMAGE_EXTRACT_AND_RUN=1      # the emulator's AppImage unpacks itself: no FUSE needed
[[ "$OS" == Linux && "${D1_BOOTSTRAP_NO_SYSTEM:-}" != 1 ]] && system_libs
if [[ ! -x "$VPY" ]] || ! "$VPY" -c 'import sys' >/dev/null 2>&1 || [[ "$(cat "$STAMP" 2>/dev/null)" != "$PYQT_PINS" ]]; then
    pick_python
    say "first start: setting up the launcher's Python environment (a minute or two)..."
    "$PY" -m venv --clear "$VENV" || die "could not create the Python environment"
    "$VPY" -m pip install --disable-pip-version-check --only-binary=:all: $PYQT_PINS || { rm -f "$STAMP"; die "pip could not install the launcher's libraries (needs a connection)"; }
    printf '%s' "$PYQT_PINS" > "$STAMP"
    say "done."
else
    say "launcher environment is ready."
fi
exec "$VPY" "$LAUNCHER" "$@"
