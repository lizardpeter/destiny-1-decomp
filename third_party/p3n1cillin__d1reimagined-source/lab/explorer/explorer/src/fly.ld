/* SPDX-License-Identifier: GPL-2.0-or-later */
ENTRY(entry)
SECTIONS { . = 0; .text : { *(.text.entry) *(.text.tick) *(.text*) *(.rodata*) *(.data*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
