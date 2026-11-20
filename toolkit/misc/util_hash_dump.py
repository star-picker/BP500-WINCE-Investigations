import hashlib, os
p = r'dump\nand_dump.bin'
def digest(algo):
    h = hashlib.new(algo)
    with open(p,'rb') as f:
        while True:
            b = f.read(8*1024*1024)
            if not b: break
            h.update(b)
    return h.hexdigest()
sha = digest('sha256'); md5 = digest('md5')
size = os.path.getsize(p)
# sample checks
f = open(p,'rb')
samples = []
for row in (0, 63488, 83968, 94208):
    f.seek(row*2112)
    samples.append((row, f.read(32).hex()))
f.close()
lines = []
lines.append('file: nand_dump.bin')
lines.append('size: %d bytes (%d pages x 2112)' % (size, size//2112))
lines.append('sha256: %s' % sha)
lines.append('md5: %s' % md5)
lines.append('')
for row, h in samples:
    lines.append('sample row %d: %s' % (row, h))
open(r'dump\nand_dump.sha256.txt','w').write('\n'.join(lines)+'\n')
print('\n'.join(lines))