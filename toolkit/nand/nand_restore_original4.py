#!/usr/bin/env python3
"""Restore the 4 registry blocks to ORIGINAL content from dump/nand_dump.bin."""
import sys, struct
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h
RAW = r'dump\nand_dump.bin'
PAGE = 2112
BLOCKS = [1471, 1473, 1486, 1490]
def wmem(d, addr, data):
    for off in range(0, len(data), 0xC0):
        a = addr + off
        d.ctrl_transfer(0x20, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, bytes(data[off:off+0xC0]), timeout=3000)
def rmem(d, addr, n):
    out = bytearray()
    while n:
        c = min(0xC0, n); a = addr + len(out)
        out += bytes(d.ctrl_transfer(0xA0, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, c, timeout=5000))
        n -= c
    return bytes(out)
def call(d, op, row=0, col=0, ln=0, expect=None, to=30):
    wmem(d, 0x7F00, struct.pack('<8I', 0x504C4459, op, row, col, ln, 0, 0, 0))
    try: d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to)
    except Exception: pass
    for _ in range(1200):
        ex = int.from_bytes(rmem(d, 0x7C0C, 4), 'little')
        if ex == (row if expect is None else expect) and int.from_bytes(rmem(d, 0x7C04, 4), 'little'):
            return int.from_bytes(rmem(d, 0x7C08, 4), 'little')
    raise RuntimeError('timeout op%d row%d' % (op, row))
def main():
    raw = open(RAW, 'rb')
    d = h.open_dev()
    payload = open(r'payload\payload.bin', 'rb').read()
    wmem(d, 0x3A00, payload)
    print('payload', len(payload), flush=True)
    for blk in BLOCKS:
        pages = list(range(blk * 64, blk * 64 + 64))
        orig = []
        for p in pages:
            raw.seek(p * PAGE)
            orig.append(raw.read(PAGE))
        r = call(d, 3, blk, expect=blk * 64)
        if r != 0:
            print('erase fail', r, flush=True); return 1
        for i, p in enumerate(pages):
            wmem(d, 0x6000, orig[i])
            r = call(d, 2, p)
            if r != 0:
                print('program fail', p, r, flush=True); return 1
        bad = 0
        for i, p in enumerate(pages):
            call(d, 5, p, 0, 0)
            if rmem(d, 0x6000, PAGE) != orig[i]:
                bad += 1
        print('block %d verify bad=%d' % (blk, bad), flush=True)
        if bad: return 1
    print('RESTORE TO ORIGINAL DONE', flush=True)
    return 0
if __name__ == '__main__':
    sys.exit(main())
