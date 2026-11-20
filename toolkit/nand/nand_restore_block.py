#!/usr/bin/env python3
"""Restore one NAND block from a raw 64-page backup file (64*2112 bytes).
Usage: python restore_block_generic.py --block 1473 --file backup/xxx.bin [--write]
"""
import sys, struct
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h
PAGE = 2112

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
    raise RuntimeError('timeout')

def main():
    do_write = '--write' in sys.argv
    blk = int(sys.argv[sys.argv.index('--block') + 1])
    path = sys.argv[sys.argv.index('--file') + 1]
    data = open(path, 'rb').read()
    assert len(data) == 64 * PAGE, len(data)
    pages = list(range(blk * 64, blk * 64 + 64))
    d = h.open_dev()
    payload = open(r'payload\payload.bin', 'rb').read()
    wmem(d, 0x3A00, payload)
    print('block', blk, 'file', path, 'write=', do_write, flush=True)
    if not do_write:
        print('DRY RUN OK'); return 0
    r = call(d, 3, blk, expect=blk * 64)
    if r != 0:
        print('erase fail', r); return 1
    for i, p in enumerate(pages):
        wmem(d, 0x6000, data[i * PAGE:(i + 1) * PAGE])
        r = call(d, 2, p)
        if r != 0:
            print('program fail', p, r); return 1
    bad = 0
    for i, p in enumerate(pages):
        call(d, 5, p, 0, 0)
        if rmem(d, 0x6000, PAGE) != data[i * PAGE:(i + 1) * PAGE]:
            bad += 1
    print('verify bad=', bad, flush=True)
    return 0 if bad == 0 else 1

if __name__ == '__main__':
    sys.exit(main())
