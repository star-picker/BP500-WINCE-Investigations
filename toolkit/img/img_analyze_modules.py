#!/usr/bin/env python3
"""Deep strings / import analysis of extracted PE modules + whole image."""
import sys, os, re, glob
import pefile

MODDIR = r'dump\modules'
IMG = r'dump\firmware_clean.bin'
REPORT = r'dump\analysis_report.txt'

def safe(b, enc='ascii'):
    if isinstance(b, (bytes, bytearray)):
        return b.decode(enc, 'replace')
    return str(b)

def pe_info(path):
    try:
        pe = pefile.PE(path)
    except Exception as e:
        return None
    out = []
    fh = pe.FILE_HEADER
    oh = pe.OPTIONAL_HEADER
    out.append('Machine=0x%04X Subsystem=%d TimeDateStamp=0x%08X SizeOfImage=0x%X Entry=0x%X' % (fh.Machine, oh.Subsystem, fh.TimeDateStamp, oh.SizeOfImage, oh.AddressOfEntryPoint))
    if hasattr(pe,'DIRECTORY_ENTRY_IMPORT'):
        dlls = [safe(e.dll) for e in pe.DIRECTORY_ENTRY_IMPORT]
        out.append('Imports: ' + ', '.join(dlls[:20]))
    if hasattr(pe,'DIRECTORY_ENTRY_EXPORT') and pe.DIRECTORY_ENTRY_EXPORT:
        exps = [safe(e.name) for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name][:20]
        out.append('Exports: ' + ', '.join(exps))
    data = open(path,'rb').read()
    strs = [safe(s) for s in re.findall(rb'[\x20-\x7e]{5,}', data)]
    for kw in ['explorer','Explorer','Launch','Finger','FINGER','Farm','Credit','Bank','POS','MIAXIS','FingerMap','.exe','.dll','CreateWindow','RegisterClass','TaskBar']:
        hit = [s for s in strs if kw in s][:4]
        if hit: out.append('KW %-12s %s' % (kw, hit))
    return out

def main():
    lines = []
    lines.append('=== extracted PE modules ===')
    for p in sorted(glob.glob(os.path.join(MODDIR,'mod_*.bin'))):
        info = pe_info(p)
        lines.append('')
        lines.append('## %s  (%d bytes)' % (os.path.basename(p), os.path.getsize(p)))
        if info is None:
            lines.append('  (pefile failed)')
        else:
            lines += ['  ' + x for x in info]
    img = open(IMG,'rb').read()
    lines.append('')
    lines.append('=== whole-image searches ===')
    exes = sorted(set(re.findall(rb'[A-Za-z0-9_\-\.]{3,40}\.(?:exe|EXE|dll|DLL)', img)))
    lines.append('unique .exe/.dll names in image: %d' % len(exes))
    for e in exes[:120]:
        lines.append('  ' + safe(e))
    for enc,label,pat in [('gbk','GBK','\u6307\u7eb9')]:
        pass
    gbk_words = ['\u6307\u7eb9', '\u519c\u6751\u4fe1\u7528\u793e', '\u5c71\u897f', '\u94f6\u884c', '\u91c7\u96c6']
    for w in gbk_words:
        b = w.encode('gbk')
        n = img.count(b)
        lines.append('GBK %-14s count=%d' % (w, n))
    for w in ['\u6307\u7eb9', '\u519c\u6751\u4fe1\u7528\u793e']:
        b = w.encode('utf-16le')
        lines.append('UTF16 %-14s count=%d' % (w, img.count(b)))
    txt = '\n'.join(lines) + '\n'
    open(REPORT,'w',encoding='utf-8').write(txt)
    print(txt[:6000])
    print('...report saved to', REPORT)

if __name__ == '__main__':
    main()