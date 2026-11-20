#!/usr/bin/env python3
"""Write the Launch50 ctlpnl patch into the 4 registry blocks, with verify+rollback."""
import sys, struct, time, os
sys.path.insert(0, r'tools')
import hw_emul_ctrl as h

RAW = r'dump\nand_dump.bin'
PAGE = 2112
SITES = [0x0B7F9147, 0x0B7F918B, 0x0B8218E3, 0x0B8240E3, 0x0B8370E3, 0x0B9CB0E3, 0x0B9CE0E3, 0x0BA47947]
OLD = '\\windows\\mstart.exe'.encode('utf-16le')
NEW = '\\windows\\ctlpnl.exe'.encode('utf-16le') + b'\x00\x00'
BLOCKS = [1471, 1473, 1486, 1490]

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
def call(d, op, row=0, col=0, ln=0, expect=None, to=30):
    wmem(d, 0x7F00, struct.pack('<8I', 0x504C4459, op, row, col, ln, 0, 0, 0))
    try: d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to)
    except Exception: pass
    for _ in range(800):
        ex = int.from_bytes(rmem(d,0x7C0C,4),'little')
        if ex == (row if expect is None else expect) and int.from_bytes(rmem(d,0x7C04,4),'little'):
            return int.from_bytes(rmem(d,0x7C08,4),'little')
    raise RuntimeError('timeout op%d row%d' % (op,row))

def block_pages(blk):
    return list(range(blk*64, blk*64+64))

def main():
    do_write = '--write' in sys.argv
    raw = open(RAW,'rb')
    d = h.open_dev()
    payload = open(r'payload\payload.bin','rb').read()
    wmem(d, 0x3A00, payload)
    print('payload', len(payload), 'write=%s' % do_write, flush=True)
    for blk in BLOCKS:
        pages = block_pages(blk)
        orig = []
        new = []
        for p in pages:
            raw.seek(p*PAGE)
            pg = bytearray(raw.read(PAGE))
            orig.append(bytes(pg))
            clean_start = p*2048
            for s in SITES:
                if clean_start <= s < clean_start+2048:
                    off_in_page = s - clean_start
                    if bytes(pg[off_in_page:off_in_page+len(OLD)]) != OLD:
                        print('site 0x%08X not found in page %d' % (s,p), flush=True)
                    pg[off_in_page:off_in_page+len(NEW)] = NEW
            new.append(bytes(pg))
        print('block %d patched pages: %d' % (blk, sum(1 for a,b in zip(orig,new) if a!=b)), flush=True)
        if not do_write:
            continue
        # erase
        r = call(d, 3, blk, expect=blk*64)
        if r != 0: print('erase fail', r, flush=True); return 1
        for i,p in enumerate(pages):
            wmem(d, 0x6000, new[i])
            r = call(d, 2, p)
            if r != 0: print('program fail page', p, r, flush=True); return 1
        # verify
        bad = 0
        for i,p in enumerate(pages):
            call(d, 5, p, 0, 0)
            rb = rmem(d, 0x6000, PAGE)
            if rb != new[i]:
                bad += 1
                if bad < 3: print('verify mismatch page', p, flush=True)
        print('block %d verify bad=%d' % (blk, bad), flush=True)
        if bad:
            print('ROLLBACK block', blk, flush=True)
            call(d, 3, blk, expect=blk*64)
            for i,p in enumerate(pages):
                wmem(d, 0x6000, orig[i])
                call(d, 2, p)
            print('rollback done', flush=True)
            return 1
    print('ALL DONE', flush=True)
    return 0

if __name__ == '__main__':
    sys.exit(main())