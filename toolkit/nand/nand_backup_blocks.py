import os, hashlib
RAW = r'dump\nand_dump.bin'
BK = r'dump\backup_blocks'
os.makedirs(BK, exist_ok=True)
# affected clean pages from patch sites (value strings)
sites = [0x0B7F9147, 0x0B7F918B, 0x0B8218E3, 0x0B8240E3, 0x0B8370E3, 0x0B9CB0E3, 0x0B9CE0E3, 0x0BA47947]
pages = sorted(set(s//2048 for s in sites))
print('sites', ['0x%08X'%s for s in sites])
print('clean pages', pages)
blocks = sorted(set(p//64 for p in pages))
print('physical blocks (64 pages each):', blocks)
raw = open(RAW,'rb')
for blk in blocks:
    start_page = blk*64
    off = start_page*2112
    size = 64*2112
    raw.seek(off)
    data = raw.read(size)
    fn = os.path.join(BK, 'block_%04d_raw_0x%08X.bin' % (blk, off))
    open(fn,'wb').write(data)
    print('  saved', os.path.basename(fn), len(data), 'sha256', hashlib.sha256(data).hexdigest()[:16])
raw.close()