# hwemul NAND payload ABI (fixed contract, maintainer-owned)

Working dir: D:/WindowsCE-investigate
Device: i.MX233 (STMP3780) under Rockbox hwemul 2.8.2, USB FEE1:DEAD.

## CRITICAL memory fact (2026-11-16)
hwemul source: `usb_buffer = oc_bufferstart` (main.c:1079) = 0x3940, and
`oc_buffersize` = 0x46C0 -> the whole 0x3940..0x8000 window is hwemul's USB
transfer buffer, NOT free memory. Anything stored there is clobbered by any
USB transfer. The earlier 'payload at 0x3940' ABI was therefore broken.
Empirically SRAM continues past 0x20000, so we use 0x10000..0x13FFF.

## Fixed memory map

  0x10000..0x126BF  payload code/rodata/data (max 0x26C0 = 9920 bytes)
  0x13000..0x1383F  page data buffer (2112 bytes = 2048 main + 64 OOB)
  0x13C00..0x13CFF  RESULT block (256 bytes) - payload writes
  0x13F00..0x13F1F  CONTROL block (32 bytes) - host writes before CALL
  hwemul stack 0x2940..0x3940 (grows down from 0x3940) - payload uses it normally
  0x0..0x3940       hwemul code/stack - DO NOT TOUCH
  0x3940..0x8000    hwemul usb_buffer - DO NOT TOUCH

## CONTROL block @ 0x13F00 (u32 LE)
  0x00 magic   0x504C4459 ("PLDY")
  0x04 op      0=diag, 1=read NAND ID, 2=read page, 3=read OOB-only
  0x08 row     page number
  0x0C column  byte offset inside page
  0x10 length  bytes to read
  0x14 flags   bit0: raw NAND bytes
  0x18..0x1F   reserved

## RESULT block @ 0x13C00 (u32 LE)
  0x00 magic   0x52455331 ("RES1")
  0x04 stage   monotonic progress marker (diagnoses hangs)
  0x08 status  0=ok, negative=error
  0x0C extra   op-specific
  0x10..0x8F   register dumps (see payload source)
  0x60..0x9F   ASCIIZ debug string
  0xA0..0xBF   last DMA descriptor dump

## Behaviour rules
  - entry symbol exactly at 0x10000, always returns (bx lr) < 1200 ms
  - freestanding C, no libc/libgcc, no 64-bit divide
  - only reads NAND; never program/erase
  - CALL = plain ARM call from hwemul; stack = hwemul stack

## Runner
  python tools/nand_dump.py --payload payload/payload.bin --op diag
  python tools/nand_dump.py --payload payload/payload.bin --op id
  python tools/nand_dump.py --payload payload/payload.bin --op page --row 0
