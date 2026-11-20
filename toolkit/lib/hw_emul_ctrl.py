#!/usr/bin/env python3
# Minimal hwemul client for Rockbox hwemul 2.8.2 on i.MX233.
# Requires: pip install pyusb libusb
# Windows: WinUSB driver must be bound to FEE1:DEAD (Zadig).
import glob, os, sys, time
import usb.core, usb.backend.libusb1, usb.util

VID, PID = 0xFEE1, 0xDEAD

def _find_dll():
    cands = []
    cands += glob.glob(os.path.join(os.path.expanduser("~"), "AppData", "Local", "harness", "agent-harness", "venv", "Lib", "site-packages", "libusb", "_platform", "windows", "x86_64", "libusb-1.0.dll"))
    cands += glob.glob(r"C:\Python*\Lib\site-packages\libusb\_platform\windows\x86_64\libusb-1.0.dll")
    cands += glob.glob("/usr/lib/*/libusb-1.0.so*")
    for c in cands:
        if os.path.exists(c):
            return c
    return None

def open_dev():
    dll = _find_dll()
    backend = usb.backend.libusb1.get_backend(find_library=(lambda x: dll) if dll else None)
    dev = usb.core.find(idVendor=VID, idProduct=PID, backend=backend)
    if dev is None:
        raise RuntimeError("hwemul device FEE1:DEAD not found")
    try:
        usb.util.claim_interface(dev, 0)
    except Exception:
        pass
    return dev

def info(dev):
    out = {}
    for idx, name, size in [(0, "version", 3), (1, "layout", 24), (2, "stmp", 4), (3, "features", 4)]:
        b = bytes(dev.ctrl_transfer(0xA0, 0, 0, idx, size, timeout=1000))
        out[name] = b.hex()
    return out

def read_mem(dev, addr, n):
    """Read n bytes from ARM address; hwemul splits into <=1024 byte transfers."""
    out = bytearray()
    while n:
        chunk = min(1024, n)
        b = dev.ctrl_transfer(0xA0, 2, addr & 0xFFFF, (addr >> 16) & 0xFFFF, chunk, timeout=2000)
        out += bytes(b)
        addr += chunk
        n -= chunk
    return bytes(out)

def write_mem(dev, addr, data):
    data = bytes(data)
    off = 0
    while off < len(data):
        chunk = min(1024, len(data) - off)
        a = addr + off
        dev.ctrl_transfer(0x20, 2, a & 0xFFFF, (a >> 16) & 0xFFFF, data[off:off+chunk], timeout=2000)
        off += chunk

def read32(dev, addr):
    return int.from_bytes(read_mem(dev, addr, 4), "little")

def write32(dev, addr, val):
    write_mem(dev, addr, int(val & 0xFFFFFFFF).to_bytes(4, "little"))

def call(dev, addr):
    return dev.ctrl_transfer(0x20, 3, addr & 0xFFFF, (addr >> 16) & 0xFFFF, None, timeout=2000)

def jump(dev, addr):
    return dev.ctrl_transfer(0x20, 4, addr & 0xFFFF, (addr >> 16) & 0xFFFF, None, timeout=2000)

if __name__ == "__main__":
    d = open_dev()
    print("device", d)
    print(info(d))
    print("layout", read_mem(d, 0x3940, 16).hex())
