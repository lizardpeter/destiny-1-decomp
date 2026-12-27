# SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Writes d1mod_js.h from prelude.js and loader.js. Run it after changing either; a test checks."""
from pathlib import Path

here = Path(__file__).resolve().parent
out = ["/* SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors",
       " * SPDX-License-Identifier: GPL-2.0-or-later",
       " * Made by gen_js.py from prelude.js and loader.js: do not edit. */"]
for name in ("prelude", "loader"):
    out.append(f"static const char k_{name}_js[] =")
    for line in (here / f"{name}.js").read_text(encoding="ascii").splitlines():
        line = line.replace("\\", "\\\\").replace('"', '\\"')
        out.append(f'    "{line}\\n"')
    out[-1] += ";"
(here / "d1mod_js.h").write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
