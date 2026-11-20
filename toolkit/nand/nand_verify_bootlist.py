#!/usr/bin/env python3
"""Read the startup-list path string from the device and check it is explorer."""
import sys, struct
sys.path.insert(0, r'toolkit\lib')
import hw_emul_ctrl as h
PAGE = 2112
OFF = 0x0B82E819
LEN = 48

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

page = OFF // 2048
off = OFF % 2048
d = h.open_dev()
wmem(d, 0x3A00, open(r'payload\payload.bin', 'rb').read())
call(d, 5, page, 0, 0)
val = rmem(d, 0x6000, PAGE)[off:off + LEN]
txt = val.decode('utf-16le', 'replace')
print('page', page, 'string:', repr(txt))
print('OK' if txt.startswith('\\Windows\\explorer.exe') else 'NOT PATCHED')
