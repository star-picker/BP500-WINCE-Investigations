#!/usr/bin/env python3
"""Scan a clean NAND image for firmware signatures."""
import sys, os

IMG = r'dump\\firmware_clean.bin'

# name, bytes, kind (hex/ascii)
SIGS = [
    ('B000FF (NK.bin)', bytes.fromhex('423030304646'), 'hex'),
    ('STMP (i.MX bootstream)', b'STMP', 'ascii'),
    ('NCB', b'NCB', 'ascii'),
    ('FAT32', b'FAT32', 'ascii'),
    ('FAT16', b'FAT16', 'ascii'),
    ('MZ (PE)', b'MZ', 'hex'),
    ('Launch50', b'Launch50', 'ascii'),
    ('regf (registry hive)', b'regf', 'ascii'),
    ('CEEX / xeec', b'xeec', 'ascii'),
    ('EBOOT', b'EBOOT', 'ascii'),
]

def find_all(data, pat, limit=50):
    out = []
    i = data.find(pat)
    while i >= 0 and len(out) < limit:
        out.append(i)
        i = data.find(pat, i + 1)
    return out

def main():
    path = sys.argv[1] if len(sys.argv) > 1 else IMG
    data = open(path, 'rb').read()
    print('image %s size %d (%.1f MiB)' % (path, len(data), len(data)/1048576.0), flush=True)
    for name, pat, kind in SIGS:
        hits = find_all(data, pat)
        print('%-24s %3d hit(s)' % (name, len(hits)), flush=True)
        for off in hits[:12]:
            print('    offset 0x%08X  page %d' % (off, off // 2048), flush=True)

if __name__ == '__main__':
    main()