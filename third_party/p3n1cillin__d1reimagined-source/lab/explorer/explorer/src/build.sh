#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Makes fly.hex (Windows, client.py puts it in) and fly-fixed.hex (Linux, linux.py puts it into the game patch). Needs gcc (x86-64) and objcopy.
cd "$(dirname "$0")" || exit 1
make_one() {   # $1 = the hex file, $2 = a flag
  t=$(mktemp -d) && gcc -O2 -mavx -mno-avx2 -ffreestanding -fPIC -fno-stack-protector -fcf-protection=none -fno-asynchronous-unwind-tables \
    -mno-red-zone -fno-math-errno -fno-tree-loop-distribute-patterns -nostdlib -static -Wl,--build-id=none -Wl,-T,fly.ld -Wall -Wextra $2 -o "$t/fly.elf" fly.c \
    && objcopy -O binary "$t/fly.elf" "$t/fly.bin" && python3 -c "import sys;d=open(sys.argv[1],'rb').read();print('\n'.join(d[i:i+60].hex() for i in range(0,len(d),60)))" "$t/fly.bin" > "$1" && echo "$1 $(wc -c < "$t/fly.bin")"; rm -r "$t"
}
make_one fly.hex && make_one fly-fixed.hex -DFIXED
