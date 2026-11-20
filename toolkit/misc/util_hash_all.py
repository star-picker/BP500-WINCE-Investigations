import hashlib, os
files = [r'dump\nand_dump.bin', r'dump\nand_dump.backup.bin', r'dump\firmware_clean.bin']
out = []
for p in files:
    if not os.path.exists(p):
        out.append('%s MISSING' % p); continue
    sha = hashlib.sha256(); md5 = hashlib.md5()
    with open(p,'rb') as f:
        while True:
            b = f.read(8*1024*1024)
            if not b: break
            sha.update(b); md5.update(b)
    out.append('%-70s %12d  sha256=%s  md5=%s' % (os.path.basename(p), os.path.getsize(p), sha.hexdigest(), md5.hexdigest()))
txt = '\n'.join(out) + '\n'
open(r'dump\CHECKSUMS.txt','w').write(txt)
print(txt)
import shutil
print('free space GB:', round(shutil.disk_usage('D:').free/1e9, 2))