#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Opens Forge, the editor for your own missions, raids, Crucible maps and game modes, in your browser (Linux, macOS).
cd "$(dirname "$0")" || exit 1
if ! node -e "process.exit(process.versions.node.split('.')[0]>=20?0:1)" 2>/dev/null; then
    echo "Forge runs on Node.js 20 or newer (https://nodejs.org)."
    exit 1
fi
exec node server.mjs
