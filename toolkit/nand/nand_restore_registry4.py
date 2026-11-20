#!/usr/bin/env python3
"""Restore the 4 registry blocks from dump/backup_blocks raw backups."""
import sys, struct, os, glob
sys.path.insert(0, r'tools')
import hw_emul_ctrl as h
BK = r'dump\backup_blocks'
PAGE = 2112

def wmem(d, addr, data):
    for off in range(0, len(data), 0xC0):
        a = addr+off
        d.ctrl_transfer(0x20, 2, a & 0xFFFF, (a>>16)&0xFFFF, bytes(data[off:off+0xC0]), timeout=3000)
def rmem(d, addr, n):
    out = bytearray()
    while n:
        c = min(0xC0, n); a = addr+len(out)
        out += bytes(d.ctrl_transfer(0xA0, 2, a & 0xFFFF, (a>>16)&0xFFFF, c, timeout=5000))
        n -= c
    return bytes(out)
def call(d, op, row=0, expect=None, to=60):
    wmem(d, 0x7F00, struct.pack('<8I', 0x504C4459, op, row, 0, 0, 0, 0, 0))
    try: d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to)
    except Exception: pass
    for _ in range(1200):
        ex = int.from_bytes(rmem(d,0x7C0C,4),'little')
        if ex == (row if expect is None else expect) and int.from_bytes(rmem(d,0x7C04,4),'little'):
            return int.from_bytes(rmem(d,0x7C08,4),'little')
    raise RuntimeError('timeout op%d row%d' % (op,row))

def main():
    files = sorted(glob.glob(os.path.join(BK,'block_*_raw_*.bin')))
    print('backup blocks:', len(files), flush=True)
    d = h.open_dev()
    payload = open(r'payload\payload.bin','rb').read()
    wmem(d, 0x3A00, payload)
    print('payload', len(payload), flush=True)
    for f in files:
        m = os.path.basename(f)
        # block_XXXX_raw_0xYYYY.bin
        blk = int(m.split('_')[1])
        data = open(f,'rb').read()
        assert len(data) == 64*PAGE, (f, len(data))
        pages = list(range(blk*64, blk*64+64))
        print('restore block', blk, 'pages', pages[0], '..', pages[-1], flush=True)
        r = call(d, 3, blk, expect=blk*64)
        if r != 0: print('erase fail', r, flush=True); return 1
        for i,p in enumerate(pages):
            pg = data[i*PAGE:(i+1)*PAGE]
            wmem(d, 0x6000, pg)
            r = call(d, 2, p)
            if r != 0: print('program fail', p, r, flush=True); return 1
        bad = 0
        for i,p in enumerate(pages):
            call(d, 5, p)
            rb = rmem(d, 0x6000, PAGE)
            if rb != data[i*PAGE:(i+1)*PAGE]: bad += 1
        print('block', blk, 'verify bad=', bad, flush=True)
        if bad: return 1
    print('RESTORE DONE', flush=True)
    return 0

if __name__ == '__main__':
    sys.exit(main())