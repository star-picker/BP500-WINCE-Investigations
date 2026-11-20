#!/usr/bin/env python3
import os, hashlib
ROOT = r'(local workspace)'
items = []
def add(p, note=''):
    fp = os.path.join(ROOT, p)
    if not os.path.exists(fp):
        items.append((p, 'MISSING', note)); return
    if os.path.isdir(fp):
        for f in sorted(os.listdir(fp)):
            add(os.path.join(p, f), note)
        return
    h = hashlib.sha256(open(fp,'rb').read()).hexdigest()
    items.append((p, h, os.path.getsize(fp), note))
for p in ['dump/nand_dump.bin','dump/firmware_clean.bin','backup/nand_dump_256MiB_backup.bin','backup/firmware_clean.bin',
          'dump/sim','dump/partitions','dump/modules','dump/reg','dump/backup_blocks','dump/samples.bin','dump/hive_records.json',
          'dump/CHECKSUMS.txt']:
    add(p)
lines = ['# 核心资产清单（不可删除）','',
 '规则：以下文件/目录是分析成果，**任何情况下不得删除或覆盖**；只允许在缺失时用 raw dump + 脚本重新生成，并在 progress.md 记录。','',
 '| 路径 | 大小 | SHA256 |','|---|---|---|']
for p, h, *rest in items:
    if h == 'MISSING':
        lines.append('| %s | MISSING | - |' % p)
    else:
        size = rest[0]
        lines.append('| %s | %d | %s |' % (p, size, h))
open(os.path.join(ROOT,'docs','CORE-ASSETS.md'),'w',encoding='utf-8').write('\n'.join(lines)+'\n')
print('wrote CORE-ASSETS.md with', len(items), 'entries')