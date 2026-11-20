#!/usr/bin/env python3
"""Heuristic scanner for CE registry records (12/16-byte header hypotheses)."""
import sys, struct, re, json
IMG = r'dump\firmware_clean.bin'
img = open(IMG,'rb').read()

def printable_utf16(b):
    if len(b) % 2: return False
    try:
        s = b.decode('utf-16le')
    except Exception:
        return False
    if not s: return False
    return all(32 <= ord(c) < 127 or 0x4e00 <= ord(c) <= 0x9fff for c in s)

def scan_range(a, b, results):
    for pos in range(a, b-16):
        # value-record layout: [u16 dataLen][u16 (type<<8|nameLen)] then name then data
        dataLen = struct.unpack_from('<H', img, pos+12)[0]
        packed = struct.unpack_from('<H', img, pos+14)[0]
        nameLen = packed & 0xFF; typ = packed >> 8
        if 1 <= nameLen <= 64 and dataLen <= 2048 and typ <= 3:
            name_off = pos+16
            nb = img[name_off:name_off+2*nameLen]
            if printable_utf16(nb):
                data_off = name_off+2*nameLen
                results.append(dict(pos=pos, kind='val', name=nb.decode('utf-16le'), dataLen=dataLen, typ=typ, data_off=data_off))
        # key-record layout: [u16 nameLen][u16 type] then name
        k_nameLen = struct.unpack_from('<H', img, pos+12)[0]
        k_type = struct.unpack_from('<H', img, pos+14)[0]
        if 1 <= k_nameLen <= 64 and k_type <= 3:
            nb = img[pos+16:pos+16+2*k_nameLen]
            if printable_utf16(nb):
                results.append(dict(pos=pos, kind='key', name=nb.decode('utf-16le'), nameLen=k_nameLen, typ=k_type))

def main():
    ranges = [(0x0B760000,0x0B9A0000), (0x0B9C0000,0x0BBC0000), (0x06700000,0x06730000), (0x04340000,0x04380000)]
    results = []
    for a,b in ranges:
        scan_range(a,b,results)
    print('total candidates', len(results))
    vals = [r for r in results if r['kind']=='val']
    keys = [r for r in results if r['kind']=='key']
    print('val candidates', len(vals), 'key candidates', len(keys))
    launch = [r for r in vals if 'Launch' in r['name']]
    print('Launch value candidates:', len(launch))
    for r in launch:
        d = img[r['data_off']:r['data_off']+min(r['dataLen'],80)]
        try: t = d.decode('utf-16le','replace')
        except Exception: t = ''
        print('  0x%08X name=%r dataLen=%d type=%d data=%r' % (r['pos'], r['name'], r['dataLen'], r['typ'], t[:40]))
    # distinct names sample
    names = sorted(set(r['name'] for r in vals))
    print('unique value names:', len(names))
    print(names[:60])
    json.dump(results[:5000], open(r'dump\hive_records.json','w'), ensure_ascii=False)

if __name__ == '__main__':
    main()