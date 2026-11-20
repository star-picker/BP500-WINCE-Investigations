import ctypes, struct, sys, time
from ctypes import wintypes

# HID API
hid = ctypes.WinDLL('hid.dll')
setupapi = ctypes.WinDLL('setupapi.dll')
kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)

class GUID(ctypes.Structure):
    _fields_ = [('Data1', wintypes.DWORD), ('Data2', wintypes.WORD), ('Data3', wintypes.WORD), ('Data4', ctypes.c_ubyte*8)]

class HIDP_CAPS(ctypes.Structure):
    _fields_ = [
        ('Usage', wintypes.USHORT),
        ('UsagePage', wintypes.USHORT),
        ('InputReportByteLength', wintypes.USHORT),
        ('OutputReportByteLength', wintypes.USHORT),
        ('FeatureReportByteLength', wintypes.USHORT),
        ('Reserved', wintypes.USHORT*17),
        ('NumberLinkCollectionNodes', wintypes.USHORT),
        ('NumberInputButtonCaps', wintypes.USHORT),
        ('NumberInputValueCaps', wintypes.USHORT),
        ('NumberInputDataIndices', wintypes.USHORT),
        ('NumberOutputButtonCaps', wintypes.USHORT),
        ('NumberOutputValueCaps', wintypes.USHORT),
        ('NumberOutputDataIndices', wintypes.USHORT),
        ('NumberFeatureButtonCaps', wintypes.USHORT),
        ('NumberFeatureValueCaps', wintypes.USHORT),
        ('NumberFeatureDataIndices', wintypes.USHORT),
    ]

def get_caps(path):
    GENERIC_READ=0x80000000; GENERIC_WRITE=0x40000000
    FILE_SHARE_READ=1; FILE_SHARE_WRITE=2; OPEN_EXISTING=3
    h = kernel32.CreateFileW(path, GENERIC_READ|GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, None, OPEN_EXISTING, 0, None)
    if h == -1:
        raise OSError(ctypes.get_last_error(), 'CreateFile failed')
    prep = ctypes.c_void_p()
    if not hid.HidD_GetPreparsedData(h, ctypes.byref(prep)):
        raise OSError(ctypes.get_last_error(), 'HidD_GetPreparsedData failed')
    caps = HIDP_CAPS()
    if hid.HidP_GetCaps(prep, ctypes.byref(caps)) != 0x00110000:  # HIDP_STATUS_SUCCESS
        raise RuntimeError('HidP_GetCaps failed')
    hid.HidD_FreePreparsedData(prep)
    kernel32.CloseHandle(h)
    return caps

def main():
    if len(sys.argv) >= 2 and sys.argv[1] == 'caps':
        import hid as h
        devs = h.enumerate(0x066f, 0x3780)
        print('found', len(devs))
        for d in devs:
            print('path', d.get('path'))
            print('product', d.get('product_string'), 'manufacturer', d.get('manufacturer_string'))
            try:
                c = get_caps(d['path'].decode('utf-8') if isinstance(d['path'], bytes) else d['path'])
                print('caps', c.Usage, hex(c.UsagePage), c.InputReportByteLength, c.OutputReportByteLength, c.FeatureReportByteLength)
            except Exception as e:
                print('caps error', e)
        return
    print('usage: python imx23_hid.py caps')

if __name__ == '__main__':
    main()
