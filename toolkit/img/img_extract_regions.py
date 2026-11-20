#!/usr/bin/env python3
import os
IMG = r'dump\firmware_clean.bin'
OUT = r'dump\partitions'
BLK = 0x10000
img = open(IMG,'rb').read()
os.makedirs(OUT, exist_ok=True)
runs = []
cur = None
for off in range(0, len(img), BLK):
    blk = img[off:off+BLK]
    nf = sum(1 for b in blk if b != 0xFF)
    used = nf > 256
    if used:
        if cur is None: cur = [off, off+BLK]
        else: cur[1] = off+BLK
    else:
        if cur is not None:
            if cur[1]-cur[0] >= 0x20000: runs.append(tuple(cur))
            cur = None
if cur is not None: runs.append(tuple(cur))
print('programmed runs: %d' % len(runs))
lines = []
for i,(a,b) in enumerate(runs):
    size = b-a
    fn = os.path.join(OUT, 'run_%02d_%08X_%08X.bin' % (i, a, size))
    open(fn,'wb').write(img[a:b])
    print('%02d 0x%08X..0x%08X size=0x%X (%d KiB)' % (i, a, b, size, size//1024))
    lines.append('%02d 0x%08X 0x%08X 0x%X %s' % (i, a, b, size, os.path.basename(fn)))
open(os.path.join(OUT,'REGIONS.txt'),'w').write('\n'.join(lines)+'\n')