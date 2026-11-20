#!/usr/bin/env python3
"""Extract real PE modules from firmware using pefile."""
import sys, os, hashlib, re
import pefile

IMG = r'dump\firmware_clean.bin'
OUTDIR = r'dump\modules'
MAXSCAN = 0x400000  # give pefile up to 4MiB past the MZ
KEYWORDS = ['explorer','FarmCredit','Farm','Credit','Finger','finger','Launch','.exe','.dll',
            'WinMain','CreateWindow','RegisterClass','TaskBar','MIAXIS','FingerMap','authentication',
            'corp','Corp','bank','Bank','POS']

def safe(s):
    if isinstance(s, (bytes, bytearray)):
        return s.decode('ascii', 'replace')
    return s.encode('ascii', 'replace').decode('ascii')

def main():
    img = open(IMG,'rb').read()
    os.makedirs(OUTDIR, exist_ok=True)
    print('image', len(img), flush=True)
    mods = []; seen = {}
    start = 0
    while True:
        i = img.find(b'MZ', start)
        if i < 0: break
        start = i + 1
        blob = img[i:i+MAXSCAN]
        try:
            pe = pefile.PE(data=blob, fast_load=True)
        except Exception:
            continue
        # compute real file size from raw sections
        end = 0
        for s in pe.sections:
            if s.PointerToRawData and s.SizeOfRawData:
                end = max(end, s.PointerToRawData + s.SizeOfRawData)
        if end == 0 or end > MAXSCAN:
            end = min(pe.OPTIONAL_HEADER.SizeOfImage, MAXSCAN)
        data = blob[:end]
        h = hashlib.sha256(data).hexdigest()
        dup = h in seen
        fn = seen[h] if dup else os.path.join(OUTDIR, 'mod_%08X_%s.bin' % (i, h[:10]))
        if not dup:
            seen[h] = fn
            open(fn,'wb').write(data)
        # strings
        strs = re.findall(rb'[\x20-\x7e]{5,}', data)
        hits = []
        for kw in KEYWORDS:
            kb = kw.encode()
            for s2 in strs:
                if kb in s2:
                    hits.append(safe(s2[:100]))
                    break
        subsys = pe.OPTIONAL_HEADER.Subsystem
        dll = bool(pe.FILE_HEADER.Characteristics & 0x2000)
        exp = []
        if not dup:
            try:
                pe2 = pefile.PE(data=data)
                if hasattr(pe2, 'DIRECTORY_ENTRY_EXPORT') and pe2.DIRECTORY_ENTRY_EXPORT:
                    exp = [safe(e.name.decode('latin1','replace')) for e in pe2.DIRECTORY_ENTRY_EXPORT.symbols if e.name][:8]
            except Exception:
                pass
        mods.append(dict(off=i, size=len(data), sha=h[:16], dup=dup, fn=fn, hits=hits[:8], dll=dll, subsys=subsys, exp=exp))
    print('valid PE modules:', len(mods), 'unique:', len(seen), flush=True)
    for m in mods:
        print('0x%08X size=0x%06X %s %s subsys=%d sha=%s' % (m['off'], m['size'], 'DLL' if m['dll'] else 'EXE', 'DUP' if m['dup'] else m['fn'], m['subsys'], m['sha']), flush=True)
        if m['exp']: print('      exports:', m['exp'], flush=True)
        for s in m['hits']: print('      str:', s, flush=True)

if __name__ == '__main__':
    main()