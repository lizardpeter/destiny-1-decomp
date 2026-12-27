#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Opens the item maker in your browser (Linux, macOS).
cd "$(dirname "$0")" || exit 1
exec python3 item_maker.py "$@"
