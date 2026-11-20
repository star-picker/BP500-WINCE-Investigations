import os, hashlib
SRC = r'dump\firmware_clean.bin'
DST = r'dump\sim\firmware_clean_launch50_explorer.bin'
os.makedirs(os.path.dirname(DST), exist_ok=True)
data = bytearray(open(SRC,'rb').read())
hits = []
needle = 'mstart'.encode('utf-16le')
st = 0
while True:
    i = data.find(needle, st)
    if i < 0: break
    st = i + 2
    # check that value path starts 18 bytes earlier with UTF-16 \\windows\\
    start = i - 18
    if start < 0: continue
    if bytes(data[start:start+18]) != '\\windows\\'.encode('utf-16le'):
        continue
    old = '\\windows\\mstart.exe'.encode('utf-16le')
    new = '\\windows\\explorer.exe'.encode('utf-16le')
    if bytes(data[start:start+len(old)]) != old:
        print('skip unexpected at 0x%08X' % start); continue
    data[start:start+len(new)] = new
    hits.append(start)
print('patched %d sites:' % len(hits), ['0x%08X'%x for x in hits])
open(DST,'wb').write(data)
sha = hashlib.sha256(bytes(data)).hexdigest()
print('dst', DST, os.path.getsize(DST), 'sha256', sha)
# verify diff count vs original
orig = open(SRC,'rb').read(0) if False else None
import hashlib as H
print('orig sha256', H.sha256(open(SRC,'rb').read()).hexdigest())