#!/usr/bin/env python3
"""Strip 64-byte OOB from a raw MX23 NAND dump (2112B/page -> 2048B/page)."""
import sys, os

SRC = r'dump\\nand_dump.bin'
DST = r'dump\\firmware_clean.bin'
PAGE_RAW = 2112
PAGE_DATA = 2048

def main():
    src = sys.argv[1] if len(sys.argv) > 1 else SRC
    dst = sys.argv[2] if len(sys.argv) > 2 else DST
    size = os.path.getsize(src)
    pages = size // PAGE_RAW
    print('src %s size %d pages %d' % (src, size, pages), flush=True)
    bad = []
    with open(src, 'rb') as f, open(dst, 'wb') as o:
        for p in range(pages):
            raw = f.read(PAGE_RAW)
            if len(raw) < PAGE_RAW:
                print('short read at page %d' % p, flush=True)
                break
            o.write(raw[:PAGE_DATA])
            oob = raw[PAGE_DATA:]
            if oob[0] != 0xFF:
                bad.append(p)
            if (p + 1) % 8192 == 0:
                print('  page %d/%d' % (p + 1, pages), flush=True)
    print('done -> %s (%d bytes)' % (dst, os.path.getsize(dst)), flush=True)
    print('pages with OOB[0] != 0xFF (possible bad-block markers): %d' % len(bad), flush=True)
    if bad[:20]:
        print('first:', bad[:20], flush=True)

if __name__ == '__main__':
    main()