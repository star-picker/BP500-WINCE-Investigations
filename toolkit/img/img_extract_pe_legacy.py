#!/usr/bin/env python3
"""Find PE (MZ) modules in a raw firmware image, extract them, and scan strings."""
import sys, os, struct, hashlib, re

IMG = r'dump\firmware_clean.bin'
OUTDIR = r'dump\modules'
KEYWORDS = ['explorer', 'explore', 'Farm', 'farm', 'Credit', 'credit', 'Finger', 'finger',
            'Launch', 'launch', '.exe', '.dll', '.EXE', '.DLL', 'WinMain', 'CreateWindow',
            'RegisterClass', 'TaskBar', 'Shenzhen', 'Nongxin', 'Rural', 'bank', 'Bank',
            'MIAXIS', 'miaz', 'POS', 'fingermap', 'authentication']

def parse_pe(img, off):
    if off + 0x40 > len(img): return None
    if img[off:off+2] != b'MZ': return None
    e_lfanew = struct.unpack_from('<I', img, off + 0x3C)[0]
    if e_lfanew < 0x40 or e_lfanew > 0x1000: return None
    pe = off + e_lfanew
    if pe + 0x18 > len(img) or img[pe:pe+4] != b'PE\x00\x00': return None
    machine, nsec, tstamp, symptr, nsym, optsize, chars = struct.unpack_from('<HHIIIHH', img, pe+4)
    opt = pe + 24
    magic = struct.unpack_from('<H', img, opt)[0] if opt+2 <= len(img) else 0
    if magic not in (0x10b, 0x20b): return None
    size_of_image = struct.unpack_from('<I', img, opt+56)[0] if opt+60 <= len(img) else 0
    entry = struct.unpack_from('<I', img, opt+16)[0] if opt+20 <= len(img) else 0
    sec = opt + optsize
    max_end = 0; secnames = []
    for i in range(nsec):
        s = sec + i*40
        if s+40 > len(img): break
        name = img[s:s+8].rstrip(b'\x00').decode('latin1','replace')
        vaddr, vsize, rawsize, rawptr = struct.unpack_from('<IIII', img, s+12-4+4) if False else struct.unpack_from('<IIII', img, s+12)
        # section struct: name[8], VirtualSize @+8, VirtualAddress @+12, SizeOfRawData @+16, PointerToRawData @+20
        vsize, vaddr, rawsize, rawptr = struct.unpack_from('<IIII', img, s+8)
        secnames.append(name)
        if rawptr and rawsize:
            max_end = max(max_end, rawptr + rawsize)
    return dict(off=off, pe=pe, machine=machine, nsec=nsec, optsize=optsize, chars=chars,
                size_of_image=size_of_image, entry=entry, secnames=secnames, raw_end=max_end)

def get_strings(data, minlen=5):
    return re.findall(rb'[\x20-\x7e]{%d,}' % minlen, data)

def main():
    img = open(IMG,'rb').read()
    print('image', len(img), flush=True)
    os.makedirs(OUTDIR, exist_ok=True)
    mods = []
    start = 0
    while True:
        i = img.find(b'MZ', start)
        if i < 0: break
        start = i + 1
        info = parse_pe(img, i)
        if not info: continue
        info['size'] = info['raw_end'] or info['size_of_image']
        mods.append(info)
    print('valid PE modules:', len(mods), flush=True)
    seen = {}
    report = []
    for m in mods:
        off, size = m['off'], m['size']
        blob = img[off:off+size]
        h = hashlib.sha256(blob).hexdigest()[:16]
        dup = h in seen
        if not dup:
            seen[h] = off
            fn = os.path.join(OUTDIR, 'mod_%08X_%s.bin' % (off, h[:8]))
            open(fn,'wb').write(blob)
        else:
            fn = 'dup of 0x%08X' % seen[h]
        strings = get_strings(blob, 5)
        hits = []
        for kw in KEYWORDS:
            kb = kw.encode()
            for s in strings:
                if kb in s:
                    hits.append(s[:80].decode('latin1','replace'))
                    break
        report.append((off, size, m['machine'], m['nsec'], ','.join(m['secnames']), h, dup, fn, hits[:6]))
    for off, size, mach, nsec, secs, h, dup, fn, hits in report:
        print('0x%08X size=0x%06X mach=0x%04X nsec=%d secs=[%s] %s %s' % (off, size, mach, nsec, secs, 'DUP' if dup else 'NEW', fn), flush=True)
        for s in hits:
            print('      str: %r' % s, flush=True)
    print('extracted', len(seen), 'unique modules to', OUTDIR, flush=True)

if __name__ == '__main__':
    main()