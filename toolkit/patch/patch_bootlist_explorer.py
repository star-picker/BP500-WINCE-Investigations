#!/usr/bin/env python3
"""Patch startup path string (NANDFlash MATS MATS.EXE) -> Windows explorer.exe, same 48-byte field."""
import sys, struct, os
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h
RAW = r'dump\nand_dump.bin'
PAGE = 2112
OFF = 0x0B82E819             # string start (clean image offset)
OLDLEN = 48                  # 24 UTF-16 chars
OLD = '\\NANDFlash\\MATS\\MATS.EXE'.encode('utf-16le')
NEWTXT = '\\Windows\\explorer.exe'
NEW = NEWTXT.encode('utf-16le')
NEW = NEW + b'\x00' * (OLDLEN - len(NEW))
assert len(OLD) == OLDLEN and len(NEW) == OLDLEN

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
    page = OFF // 2048
    blk = page // 64
    off_in_page = OFF % 2048
    print('OFF 0x%08X page %d block %d off_in_page 0x%X' % (OFF, page, blk, off_in_page), flush=True)
    raw = open(RAW, 'rb')
    raw.seek(page * PAGE)
    orig = bytearray(raw.read(PAGE))
    assert bytes(orig[off_in_page:off_in_page+OLDLEN]) == OLD, bytes(orig[off_in_page:off_in_page+OLDLEN])
    newpg = bytearray(orig)
    newpg[off_in_page:off_in_page+OLDLEN] = NEW
    print('old=%r' % OLD.decode('utf-16le'), flush=True)
    print('new=%r' % NEW.decode('utf-16le'), flush=True)
    d = h.open_dev()
    payload = open(r'payload\payload.bin', 'rb').read()
    wmem(d, 0x3A00, payload)
    call(d, 5, page, 0, 0)
    cur = rmem(d, 0x6000, PAGE)
    print('device page matches dump:', cur == bytes(orig), flush=True)
    if not do_write:
        print('DRY RUN OK'); return 0
    if cur != bytes(orig):
        print('ABORT: device differs'); return 2
    # backup whole block
    pages = list(range(blk * 64, blk * 64 + 64))
    backup = []
    for p in pages:
        call(d, 5, p, 0, 0)
        backup.append(rmem(d, 0x6000, PAGE))
    bp = r'dump\backup_blocks\block_%d_raw_pre_matspath_0x%08X.bin' % (blk, blk * 64 * 2048)
    with open(bp, 'wb') as f:
        for b in backup: f.write(b)
    print('backup', bp, flush=True)
    r = call(d, 3, blk, expect=blk * 64)
    if r != 0:
        print('erase fail', r, flush=True); return 1
    for i, p in enumerate(pages):
        pg = newpg if p == page else backup[i]
        wmem(d, 0x6000, pg)
        r = call(d, 2, p)
        if r != 0:
            print('program fail', p, r, flush=True); return 1
    bad = 0
    for i, p in enumerate(pages):
        call(d, 5, p, 0, 0)
        exp = newpg if p == page else backup[i]
        if rmem(d, 0x6000, PAGE) != exp: bad += 1
    print('block %d verify bad=%d' % (blk, bad), flush=True)
    if bad:
        print('ROLLBACK', flush=True)
        call(d, 3, blk, expect=blk * 64)
        for i, p in enumerate(pages):
            wmem(d, 0x6000, backup[i]); call(d, 2, p)
        return 1
    print('DONE', flush=True)
    return 0
if __name__ == '__main__':
    sys.exit(main())
