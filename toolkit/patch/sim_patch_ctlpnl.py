import os, hashlib
SRC = r'dump\firmware_clean.bin'
DST = r'dump\sim\firmware_clean_launch50_ctlpnl.bin'
os.makedirs(os.path.dirname(DST), exist_ok=True)
data = bytearray(open(SRC,'rb').read())
needle = b'm\x00s\x00t\x00a\x00r\x00t\x00'
hits = []
st = 0
while True:
    i = data.find(needle, st)
    if i < 0: break
    st = i+1
    start = i-18
    if bytes(data[start:start+18]) != '\\windows\\'.encode('utf-16le'): continue
    old = '\\windows\\mstart.exe'.encode('utf-16le')
    new = '\\windows\\ctlpnl.exe'.encode('utf-16le') + b'\x00\x00'  # 19 chars + NUL = 40 bytes
    if bytes(data[start:start+len(old)]) != old: continue
    if len(new) != len(old)+2:
        print('length mismatch'); break
    data[start:start+len(new)] = new
    hits.append(start)
open(DST,'wb').write(data)
print('patched sites', len(hits), ['0x%08X'%x for x in hits])
print('dst', DST, 'sha256', hashlib.sha256(bytes(data)).hexdigest())