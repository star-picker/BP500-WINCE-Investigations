#!/usr/bin/env python3
"""Walk CE registry records from a known record start using the 12B-header hypothesis."""
import sys, struct
IMG = r'dump\firmware_clean.bin'
img = open(IMG,'rb').read()

def walk(start, count=200, verbose=True):
    pos = start
    recs = []
    for i in range(count):
        if pos+12 > len(img): break
        hdr = img[pos:pos+12]
        dataLen = struct.unpack_from('<H', hdr, 8)[0]
        packed = struct.unpack_from('<H', hdr, 10)[0]
        nameLen = packed & 0xFF
        typ = packed >> 8
        if nameLen == 0 or nameLen > 64 or dataLen > 4096:
            if verbose: print('stop at 0x%08X: dataLen=%d packed=%04X' % (pos, dataLen, packed))
            break
        name_off = pos+12
        name = img[name_off:name_off+2*nameLen].decode('utf-16le','replace')
        data_off = name_off+2*nameLen
        data = img[data_off:data_off+dataLen]
        recs.append(dict(pos=pos, typ=typ, name=name, dataLen=dataLen, data=data, hdr=hdr))
        pos = data_off + dataLen
    return recs

if __name__ == '__main__':
    start = int(sys.argv[1], 0) if len(sys.argv)>1 else 0x0B7E3067-12
    n = int(sys.argv[2]) if len(sys.argv)>2 else 40
    recs = walk(start, n)
    print('records:', len(recs))
    for r in recs:
        d = r['data']
        preview = d[:24].hex()
        txt = ''
        if r['typ'] == 2:
            try: txt = d.decode('utf-16le','replace')

            except Exception: txt = ''
        print('0x%08X type=%d name=%-24r dataLen=%3d data=%s %r' % (r['pos'], r['typ'], r['name'], r['dataLen'], preview, txt[:40]))