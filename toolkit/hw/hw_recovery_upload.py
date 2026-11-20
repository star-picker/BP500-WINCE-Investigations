import ctypes, struct, sys, time, os
from ctypes import wintypes
import hid

class HIDP_CAPS(ctypes.Structure):
    _fields_ = [
        ('Usage', wintypes.USHORT), ('UsagePage', wintypes.USHORT),
        ('InputReportByteLength', wintypes.USHORT), ('OutputReportByteLength', wintypes.USHORT),
        ('FeatureReportByteLength', wintypes.USHORT), ('Reserved', wintypes.USHORT*17),
        ('NumberLinkCollectionNodes', wintypes.USHORT), ('NumberInputButtonCaps', wintypes.USHORT),
        ('NumberInputValueCaps', wintypes.USHORT), ('NumberInputDataIndices', wintypes.USHORT),
        ('NumberOutputButtonCaps', wintypes.USHORT), ('NumberOutputValueCaps', wintypes.USHORT),
        ('NumberOutputDataIndices', wintypes.USHORT), ('NumberFeatureButtonCaps', wintypes.USHORT),
        ('NumberFeatureValueCaps', wintypes.USHORT), ('NumberFeatureDataIndices', wintypes.USHORT),
    ]

hid_dll = ctypes.WinDLL('hid.dll')
kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)

def get_caps(path):
    GENERIC_READ=0x80000000; GENERIC_WRITE=0x40000000
    h = kernel32.CreateFileW(path, GENERIC_READ|GENERIC_WRITE, 3, None, 3, 0, None)
    if h == -1:
        raise OSError(ctypes.get_last_error(), 'CreateFile failed')
    prep = ctypes.c_void_p()
    if not hid_dll.HidD_GetPreparsedData(h, ctypes.byref(prep)):
        raise OSError(ctypes.get_last_error(), 'HidD_GetPreparsedData failed')
    caps = HIDP_CAPS()
    if hid_dll.HidP_GetCaps(prep, ctypes.byref(caps)) != 0x00110000:
        raise RuntimeError('HidP_GetCaps failed')
    hid_dll.HidD_FreePreparsedData(prep)
    kernel32.CloseHandle(h)
    return caps

def find_device():
    devs = hid.enumerate(0x066f, 0x3780)
    if not devs:
        raise RuntimeError('066f:3780 not found')
    d = devs[0]
    path = d['path']
    path_s = path.decode('utf-8') if isinstance(path, bytes) else path
    return d, path, path_s

def upload(sb_path):
    d, path, path_s = find_device()
    caps = get_caps(path_s)
    out_len = caps.OutputReportByteLength
    in_len = caps.InputReportByteLength
    print(f'device {path_s}')
    print(f'caps in={in_len} out={out_len}')
    data = open(sb_path, 'rb').read()
    print(f'payload {sb_path} {len(data)} bytes')
    dev = hid.device()
    dev.open_path(path)
    dev.set_nonblocking(0)

    cbw = bytearray(31)
    struct.pack_into('<I', cbw, 0, 0x43544C42)  # BLTC
    struct.pack_into('<I', cbw, 4, 1)           # tag
    struct.pack_into('<I', cbw, 8, len(data))   # xfer length LE
    cbw[12] = 0                                  # flags
    cbw[13:15] = b'\x00\x00'
    cbw[15] = 2                                  # BLTC_DOWNLOAD_FW
    struct.pack_into('>I', cbw, 16, len(data))  # CDB length big-endian
    # reserved 20..30 remain zero

    report = bytearray([0xDB]) * out_len
    report[0] = 1
    report[1:1+31] = cbw
    n = dev.write(bytes(report))
    print('cbw write', n)
    if n <= 0:
        raise RuntimeError('cbw write failed')

    chunk = out_len - 1
    pos = 0
    count = 0
    while pos < len(data):
        part = data[pos:pos+chunk]
        report = bytearray([0xDB]) * out_len
        report[0] = 2
        report[1:1+len(part)] = part
        n = dev.write(bytes(report))
        if n <= 0:
            raise RuntimeError(f'data write failed at {pos}: {n}')
        pos += len(part)
        count += 1
        if count % 50 == 0:
            print(f'  {pos}/{len(data)}')
    print('data sent', pos, 'reports', count)
    time.sleep(0.05)
    try:
        resp = dev.read(in_len, 2000)
        print('status read', len(resp), resp[:20])
        if len(resp) >= 14:
            sig = struct.unpack_from('<I', bytes(resp), 1)[0]
            status = resp[13]
            print(f'csw sig=0x{sig:08x} status={status}')
    except Exception as e:
        print('status read error', e)
    dev.close()
    print('done')

if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] != 'upload':
        print('usage: python imx23_hid.py upload <file.sb>')
        sys.exit(1)
    upload(sys.argv[2])
