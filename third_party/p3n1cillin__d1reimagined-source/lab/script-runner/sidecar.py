# SPDX-License-Identifier: GPL-2.0-or-later
"""Entry point: D1_AH_SCRIPTS_SIDECAR=python3 lab/script-runner/sidecar.py (or node sidecar.mjs). See d1script/sidecar.py."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d1script.sidecar import main
main()
