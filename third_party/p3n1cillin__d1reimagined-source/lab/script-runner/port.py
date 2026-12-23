# SPDX-License-Identifier: GPL-2.0-or-later
"""Entry point: py -3 port.py SRC_FOLDER SRC_EXPORT DST_EXPORT DST_ACTIVITY OUT_FOLDER. See d1script/port.py."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d1script.port import main
main(*sys.argv[1:6])
