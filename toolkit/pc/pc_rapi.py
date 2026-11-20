#!/usr/bin/env python3
"""Minimal RAPI (rapi.dll, ANSI API) client for WinCE device access from PC."""
import ctypes, ctypes.wintypes as w, sys, os

rapi = ctypes.WinDLL('rapi.dll')
HRESULT = ctypes.c_long
HANDLE = ctypes.c_void_p
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

class FILETIME(ctypes.Structure):
    _fields_ = [("dwLowDateTime", w.DWORD), ("dwHighDateTime", w.DWORD)]

class WIN32_FIND_DATAA(ctypes.Structure):
    _fields_ = [
        ("dwFileAttributes", w.DWORD),
        ("ftCreationTime", FILETIME),
        ("ftLastAccessTime", FILETIME),
        ("ftLastWriteTime", FILETIME),
        ("nFileSizeHigh", w.DWORD),
        ("nFileSizeLow", w.DWORD),
        ("dwOID", w.DWORD),
        ("cFileName", ctypes.c_char * 260),
    ]

rapi.CeRapiInit.restype = HRESULT
rapi.CeRapiInit.argtypes = []
rapi.CeRapiUninit.restype = HRESULT
rapi.CeRapiUninit.argtypes = []
rapi.CeFindFirstFile.restype = HANDLE
rapi.CeFindFirstFile.argtypes = [ctypes.c_char_p, ctypes.POINTER(WIN32_FIND_DATAA)]
rapi.CeFindNextFile.restype = w.BOOL
rapi.CeFindNextFile.argtypes = [HANDLE, ctypes.POINTER(WIN32_FIND_DATAA)]
rapi.CeFindClose.restype = w.BOOL
rapi.CeFindClose.argtypes = [HANDLE]
rapi.CeCreateFile.restype = HANDLE
rapi.CeCreateFile.argtypes = [ctypes.c_char_p, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, ctypes.c_void_p]
rapi.CeReadFile.restype = w.BOOL
rapi.CeReadFile.argtypes = [HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), ctypes.c_void_p]
rapi.CeWriteFile.restype = w.BOOL
rapi.CeWriteFile.argtypes = [HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), ctypes.c_void_p]
rapi.CeCloseHandle.restype = w.BOOL
rapi.CeCloseHandle.argtypes = [HANDLE]
rapi.CeGetFileSize.restype = w.DWORD
rapi.CeGetFileSize.argtypes = [HANDLE, ctypes.POINTER(w.DWORD)]
rapi.CeCreateDirectory.restype = w.BOOL
rapi.CeCreateDirectory.argtypes = [ctypes.c_char_p, ctypes.c_void_p]
rapi.CeDeleteFile.restype = w.BOOL
rapi.CeDeleteFile.argtypes = [ctypes.c_char_p]
rapi.CeMoveFile.restype = w.BOOL
rapi.CeMoveFile.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
rapi.CeCopyFile.restype = w.BOOL
rapi.CeCopyFile.argtypes = [ctypes.c_char_p, ctypes.c_char_p, w.BOOL]

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
CREATE_ALWAYS = 2

def enc(s):
    return s.encode('mbcs', 'replace') if isinstance(s, str) else s

def init():
    return rapi.CeRapiInit()

def uninit():
    rapi.CeRapiUninit()

def listdir(path):
    fd = WIN32_FIND_DATAA()
    h = rapi.CeFindFirstFile(enc(path), ctypes.byref(fd))
    if not h or h == INVALID_HANDLE_VALUE:
        return []
    out = []
    while True:
        name = fd.cFileName.decode('mbcs', 'replace')
        if name and name not in ('.', '..'):
            out.append((name, fd.dwFileAttributes, (fd.nFileSizeHigh << 32) | fd.nFileSizeLow))
        if not rapi.CeFindNextFile(h, ctypes.byref(fd)):
            break
    rapi.CeFindClose(h)
    return out

def readfile(path, maxlen=1 << 24):
    h = rapi.CeCreateFile(enc(path), GENERIC_READ, 0, None, OPEN_EXISTING, 0, None)
    if not h or h == INVALID_HANDLE_VALUE:
        raise OSError('open failed: %s' % path)
    data = bytearray()
    buf = ctypes.create_string_buffer(65536)
    n = w.DWORD(0)
    while len(data) < maxlen:
        if not rapi.CeReadFile(h, buf, 65536, ctypes.byref(n), None) or n.value == 0:
            break
        data += buf.raw[:n.value]
    rapi.CeCloseHandle(h)
    return bytes(data)

def writefile(path, data):
    h = rapi.CeCreateFile(enc(path), GENERIC_WRITE, 0, None, CREATE_ALWAYS, 0, None)
    if not h or h == INVALID_HANDLE_VALUE:
        raise OSError('create failed: %s' % path)
    off = 0
    n = w.DWORD(0)
    while off < len(data):
        chunk = bytes(data[off:off + 65536])
        buf = ctypes.create_string_buffer(chunk)
        if not rapi.CeWriteFile(h, buf, len(chunk), ctypes.byref(n), None):
            rapi.CeCloseHandle(h)
            raise OSError('write failed at %d' % off)
        off += n.value
    rapi.CeCloseHandle(h)
    return True

if __name__ == '__main__':
    hr = init()
    print('CeRapiInit hr=0x%08X' % (hr & 0xFFFFFFFF))
    if hr != 0:
        sys.exit(1)
    try:
        for p in ['\\*.*', '\\Windows\\*.exe', '\\NANDFlash\\*.*', '\\Program Files\\*.*', '\\My Documents\\*.*']:
            try:
                items = listdir(p)
                print('== %s (%d)' % (p, len(items)))
                for name, attr, size in items[:50]:
                    print('   %-40r attr=0x%X size=%d' % (name, attr, size))
            except Exception as e:
                print('== %s ERROR %s' % (p, e))
    finally:
        uninit()
