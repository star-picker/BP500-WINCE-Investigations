#!/usr/bin/env python3
import sys, struct, time, os
sys.path.insert(0, r'tools')
import hw_emul_ctrl as h

OUT = r'dump\\nand_dump.bin'
PAGES = 131072
PAGE = 2112
CH = 0xC0

def wmem(d, addr, data):
    d.ctrl_transfer(0x20, 2, addr & 0xFFFF, addr >> 16, bytes(data), timeout=3000)
def rmem(d, addr, n):
    out = bytearray()
    while n:
        c = min(CH, n); a = addr + len(out)
        out += bytes(d.ctrl_transfer(0xA0, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, c, timeout=5000))
        n -= c
    return bytes(out)
def upload(d, payload):
    for off in range(0, len(payload), CH):
        wmem(d, 0x3A00 + off, payload[off:off+CH])

def page(d, row, to_ms=15):
    wmem(d, 0x7F00, struct.pack('<8I', 0x504C4459, 5, row, 0, 0, 0, 0, 0))
    try:
        d.ctrl_transfer(0x20, 3, 0x3A00, 0, None, timeout=to_ms)
    except Exception:
        pass
    for _ in range(400):
        if int.from_bytes(rmem(d, 0x7C0C, 4), 'little') == row:
            nf = int.from_bytes(rmem(d, 0x7E00, 4), 'little')
            if nf == 0:
                return b'\xff' * PAGE
            return rmem(d, 0x6000, PAGE)
    raise RuntimeError('row %d timeout' % row)

def main():
    limit = int(sys.argv[1]) if len(sys.argv) > 1 else PAGES
    start = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    out = sys.argv[3] if len(sys.argv) > 3 else OUT
    pl = sys.argv[4] if len(sys.argv) > 4 else r'payload\\payload.bin'
    payload = open(pl,'rb').read()
    d = h.open_dev()
    upload(d, payload)
    print('payload %d uploaded' % len(payload), flush=True)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    f = open(out, 'r+b' if (start and os.path.exists(out)) else 'wb')
    f.seek(start * PAGE)
    t0 = time.time(); ok = 0
    end = min(start + limit, PAGES)
    for row in range(start, end):
        tries = 0
        while True:
            try:
                data = page(d, row); break
            except Exception as e:
                tries += 1
                if tries >= 3: raise
                time.sleep(0.05)
        f.write(data); ok += 1
        if ok % 512 == 0:
            el = time.time() - t0; rate = el / ok
            print('row %6d/%d %.2f ms/page elapsed %.0fs eta %.0fs' % (row, end, rate*1000, el, rate*(end-row-1)), flush=True)
            f.flush()
    f.close()
    print('DONE %d pages in %.1fs -> %s' % (ok, time.time()-t0, out), flush=True)

if __name__ == '__main__':
    main()