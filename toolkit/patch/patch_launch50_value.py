#!/usr/bin/env python3
"""Generic Launch50 value writer (40B fixed length, 8 sites, 4 blocks).
Reads current pages from device, backs them up, patches, verifies, rolls back on failure.
Usage: python write_patch_launch50_value.py --value '\windows\zzzzzzzz' [--write]
"""
import sys, struct, os
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h

PAGE = 2112
SITES = [0x0B7F9147, 0x0B7F918B, 0x0B8218E3, 0x0B8240E3, 0x0B8370E3, 0x0B9CB0E3, 0x0B9CE0E3, 0x0BA47947]
BLOCKS = [1471, 1473, 1486, 1490]
KNOWN_OLD = [
    '\\windows\\mstart.exe'.encode('utf-16le') + b'\x00\x00',
    '\\windows\\explorer'.encode('utf-16le') + b'\x00' * 6,
    '\\windows\\ctlpnl.exe'.encode('utf-16le') + b'\x00\x00',
]

def wmem(d, addr, data):
    for off in range(0, len(data), 0xC0):
        a = addr + off
        d.ctrl_transfer(0x20, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, bytes(data[off:off + 0xC0]), timeout=3000)

def rmem(d, addr, n):
    out = bytearray()
    while n:
        c = min(0xC0, n); a = addr + len(out)
        out += bytes(d.ctrl_transfer(0xA0, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, c, timeout=5000))
        n -= c
    return bytes(out)

def call(d, op, row=0, col=0, ln=0, expect=None, to=30):
    wmem(d, 0x7F00, struct.pack('<8I', 0x504C4459, op, row, col, ln, 0, 0, 0))
    try:
        d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to)
    except Exception:
        pass
    for _ in range(1200):
        ex = int.from_bytes(rmem(d, 0x7C0C, 4), 'little')
        if ex == (row if expect is None else expect) and int.from_bytes(rmem(d, 0x7C04, 4), 'little'):
            return int.from_bytes(rmem(d, 0x7C08, 4), 'little')
    raise RuntimeError('timeout op%d row%d' % (op, row))

def main():
    if '--value' not in sys.argv:
        print('need --value'); return 2
    val = sys.argv[sys.argv.index('--value') + 1]
    do_write = '--write' in sys.argv
    new = val.encode('utf-16le')
    if len(new) > 40:
        print('value too long: %d bytes' % len(new)); return 2
    new = new + b'\x00' * (40 - len(new))
    print('value=%r bytes=%d write=%s' % (val, len(new), do_write), flush=True)
    d = h.open_dev()
    payload = open(r'payload\payload.bin', 'rb').read()
    wmem(d, 0x3A00, payload)
    print('payload', len(payload), flush=True)

    plan = []
    for blk in BLOCKS:
        pages = list(range(blk * 64, blk * 64 + 64))
        cur = []
        for p in pages:
            call(d, 5, p, 0, 0)
            cur.append(rmem(d, 0x6000, PAGE))
        newpages = []
        for p, pg in zip(pages, cur):
            pg = bytearray(pg)
            clean_start = p * 2048
            for s in SITES:
                if clean_start <= s < clean_start + 2048:
                    off = s - clean_start
                    old40 = bytes(pg[off:off + 40])
                    if old40 not in KNOWN_OLD:
                        print('WARN site 0x%08X unexpected old: %r' % (s, old40), flush=True)
                    pg[off:off + 40] = new
            newpages.append(bytes(pg))
        print('block %d patched pages=%d' % (blk, sum(1 for a, b in zip(cur, newpages) if a != b)), flush=True)
        plan.append((blk, pages, cur, newpages))

    if not do_write:
        print('DRY RUN OK'); return 0

    for blk, pages, cur, newpages in plan:
        bpath = r'dump\backup_blocks\block_%d_raw_pre_negtest_0x%08X.bin' % (blk, blk * 64 * 2048)
        with open(bpath, 'wb') as f:
            for pg in cur:
                f.write(pg)
        print('backup', bpath, flush=True)
        r = call(d, 3, blk, expect=blk * 64)
        if r != 0:
            print('erase fail', r, flush=True); return 1
        for i, p in enumerate(pages):
            wmem(d, 0x6000, newpages[i])
            r = call(d, 2, p)
            if r != 0:
                print('program fail', p, r, flush=True); return 1
        bad = 0
        for i, p in enumerate(pages):
            call(d, 5, p, 0, 0)
            if rmem(d, 0x6000, PAGE) != newpages[i]:
                bad += 1
        print('block %d verify bad=%d' % (blk, bad), flush=True)
        if bad:
            print('ROLLBACK block', blk, flush=True)
            call(d, 3, blk, expect=blk * 64)
            for i, p in enumerate(pages):
                wmem(d, 0x6000, cur[i]); call(d, 2, p)
            return 1
    print('ALL DONE', flush=True)
    return 0

if __name__ == '__main__':
    sys.exit(main())
