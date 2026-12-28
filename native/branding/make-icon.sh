#!/usr/bin/env bash
# Maintainer tool only. Render the clean paths on a square, with a fine light
# edge so the black emblem remains visible on dark taskbars.
set -euo pipefail
cd "$(dirname "$0")"
sed -e 's/width="430.4" height="399" viewBox="562 665 430.4 399"/width="480" height="480" viewBox="537.2 624.5 480 480"/' \
    -e 's/<g id="tricorn">/<g id="tricorn" stroke="white" stroke-width="23" stroke-linejoin="round" style="paint-order:stroke fill">/' \
    D1-Tricorn.svg |
    inkscape --pipe --export-type=png --export-width=2048 --export-filename=- |
    magick png:- -strip -depth 8 -type TrueColorAlpha -define icon:auto-resize=256,128,96,64,48,40,32,28,24,20,16 icons/D1.ico
