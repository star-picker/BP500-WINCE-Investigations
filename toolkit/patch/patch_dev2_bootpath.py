#!/usr/bin/env python3
"""Device2 boot path patch: \\NANDFlash\\MATS\\MATS.EXE -> \\Windows\\explorer.exe

Same 0x3A00 ABI as ancestral patch scripts (read op5 / erase op3 / program op2).
Reads live blocks, backs them up to backup2/, patches 48B path values in place,
then (with --write) erases+reprograms block and verifies.
"""
import sys, struct, os, hashlib
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h

PAGE = 2112
OLD = '\\NANDFlash\\MATS\\MATS.EXE'.encode('utf-16le')  # 48 bytes
NEW = '\\Windows\\explorer.exe'.encode('utf-16le')
NEW = NEW + b'\x00' * (len(OLD) - len(NEW))
SITES = [0x776A61B, 0x7D1559B]
BLOCKS = sorted(set((s // PAGE) // 64 for s in SITES))
BACKUP_DIR = r'backup2'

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
    try:
        d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to)
    except Exception:
        pass
    for _ in range(2000):
        ex = int.from_bytes(rmem(d, 0x7C0C, 4), 'little')
        if ex == (row if expect is None else expect) and int.from_bytes(rmem(d, 0x7C04, 4), 'little'):
            return int.from_bytes(rmem(d, 0x7C08, 4), 'little')
    raise RuntimeError('timeout op%d row%d' % (op, row))

def main():
    do_write = '--write' in sys.argv
    os.makedirs(BACKUP_DIR, exist_ok=True)
    d = h.open_dev()
    payload = open(r'payload\payload.bin', 'rb').read()
    wmem(d, 0x3A00, payload)
    print('payload %d uploaded, blocks=%r' % (len(payload), BLOCKS), flush=True)
    plans = []
    found_sites = 0
    for blk in BLOCKS:
        pages = list(range(blk * 64, blk * 64 + 64))
        cur = []
        for p in pages:
            call(d, 5, p, 0, 0)
            cur.append(rmem(d, 0x6000, PAGE))
        newpages = []
        for p, pg in zip(pages, cur):
            pg = bytearray(pg)
            # locate OLD bytes anywhere in the page (offset math is fragile)
            idx = 0
            while True:
                inpage = pg.find(OLD, idx)
                if inpage < 0: break
                found_sites += 1
                pg[inpage:inpage+len(OLD)] = NEW
                idx = inpage + len(OLD)
            newpages.append(bytes(pg))
        plans.append((blk, pages, cur, newpages))
    print('sites matched %d/%d' % (found_sites, len(SITES)), flush=True)
    if not do_write:
        for blk, pages, cur, newpages in plans:
            changed = sum(1 for a,b in zip(cur,newpages) if a!=b)
            print('block %d dry: changed pages=%d' % (blk, changed), flush=True)
        print('DRY RUN OK'); return 0
    for blk, pages, cur, newpages in plans:
        bpath = os.path.join(BACKUP_DIR, 'block_%d_pre_dev2path_0x%08X.bin' % (blk, blk*64*PAGE))
        with open(bpath, 'wb') as f:
            for pg in cur: f.write(pg)
        print('backup %s sha=%s' % (bpath, hashlib.sha256(open(bpath,'rb').read()).hexdigest()[:16]), flush=True)
        r = call(d, 3, blk, expect=blk * 64)
        print('erase block %d ret=%d' % (blk, r), flush=True)
        if r != 0: return 1
        for i, p in enumerate(pages):
            wmem(d, 0x6000, newpages[i])
            r = call(d, 2, p)
            if r != 0:
                print('program fail page %d ret=%d' % (p, r), flush=True); return 1
        bad = 0
        for i, p in enumerate(pages):
            call(d, 5, p, 0, 0)
            if rmem(d, 0x6000, PAGE) != newpages[i]: bad += 1
        print('block %d verify bad=%d' % (blk, bad), flush=True)
        if bad: return 1
    print('DONE')
    return 0

if __name__ == '__main__':
    sys.exit(main())