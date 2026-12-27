#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Destiny explorer on Linux: loads you into any zone of the game, the cut ones too. README.md says how.
#   bash EXPLORE-LINUX.sh                start, as the launcher does it with "Test server on This PC"
#   bash EXPLORE-LINUX.sh this-pc        the same with the Guardian of "Our servers, hosted on this PC", from now on (back: test)
#   bash EXPLORE-LINUX.sh --check        try everything out except the game itself
#   bash EXPLORE-LINUX.sh --app FOLDER   when it does not find Project Tiger by itself (the folder with Play-Linux.sh)
#   bash EXPLORE-LINUX.sh --wayland      leave the game's window to Wayland: no keys and no list in the game, only typing here
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)" || exit 1
self="$here/$(basename "${BASH_SOURCE[0]}")"
if [ ! -t 0 ] && [ ! -t 1 ] && [ -z "${D1_EXPLORER_WINDOW:-}" ]; then      # double-clicked: it needs a terminal to talk in
    export D1_EXPLORER_WINDOW=1
    for t in konsole alacritty kitty foot gnome-terminal kgx ptyxis xfce4-terminal xterm; do
        command -v "$t" >/dev/null 2>&1 || continue
        case "$t" in
            gnome-terminal|kgx|ptyxis) exec "$t" -- bash "$self" "$@" ;;
            kitty|foot) exec "$t" bash "$self" "$@" ;;
            xfce4-terminal) exec "$t" -x bash "$self" "$@" ;;
            *) exec "$t" -e bash "$self" "$@" ;;
        esac
    done
fi
data="${XDG_DATA_HOME:-$HOME/.local/share}"
python=""
for p in "$(command -v python3)" "$(command -v python)" "$data/ProjectTiger/venv/bin/python"; do      # the last one: the launcher's own
    [ -n "$p" ] && "$p" -c 'import sys, ctypes, termios; sys.exit(sys.version_info < (3, 9))' >/dev/null 2>&1 && { python="$p"; break; }
done
if [ -z "$python" ]; then
    echo "Python 3.9 or newer is needed. On CachyOS and Arch:  sudo pacman -S --needed python"
    code=1
else
    if [ -t 1 ]; then
        printf '\033]0;Destiny explorer\007'
        [ "$(tput cols 2>/dev/null || echo 120)" -ge 112 ] || printf '\033[8;46;118t'      # a wider window, where the terminal allows it
    fi
    "$python" -B "$here/explorer/explore.py" "$@"
    code=$?
fi
if [ -t 0 ] && { [ "$code" -ne 0 ] || [ -n "${D1_EXPLORER_WINDOW:-}" ]; }; then
    read -r -p "Press Enter to close. " _
fi
exit "$code"
