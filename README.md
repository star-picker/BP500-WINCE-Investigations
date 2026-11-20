# BP500-WINCE-Investigations

Reverse-engineering notes, research tooling and a self-contained application for the
**BP-500 / MIAXIS bank terminal** (Freescale i.MX233 / STMP3780, Windows CE 6.0, ARMv5TEJ).

> **Research / preservation project.** Work was performed on hardware owned by the author.
> No bank customer data, firmware images, vendor DLLs or proprietary binaries are included
> in this repository. See [NOTICE.md](NOTICE.md) and [LICENSE](LICENSE).

## What is inside

| Path | Contents |
|---|---|
| `bpmgr/` | `bpmgr` — a from-scratch WinCE MFC-free C application: multi-user archive, fingerprint enrollment/verification (FGT RT1011 module via vendor API), RFID card read/write, audit events, CSV export, GPS page, admin gating. Built with eVC4 for ARMv4/ARMv5. |
| `toolkit/` | Python research tooling: NAND read/backup/restore over hwemul (i.MX233 recovery + Rockbox hwemul 2.8.2), firmware extraction, registry-hive parsing, boot-path patching helpers. |
| `payload/` | Source of the small bare-metal NAND payload used with hwemul (read/program/erase operations). |
| `docs/` | Hardware/OS analysis: NAND layout, registry hive format, MATS startup chain, payload ABI, unlock method notes. |

## Hardware / platform summary

- SoC: Freescale i.MX233 (STMP3780), ARM926EJ-S, ARMv5TEJ
- OS: Windows CE 6.0, 320x480 touchscreen, fullscreen shell
- Storage: 2 Gbit NAND (K9F2G08U0C), FAT partitions (`\NANDFlash`), SD card (`\SDMemory`)
- Peripherals used by `bpmgr`: fingerprint module (FGT RT1011, vendor `MFPS.dll`), RFID reader (`MRFID.dll`), power control (`MPOWER.dll`), GPS (`MGPS.dll`), SQLite CE (`SQLITECE.dll`), image decoder (`MIMAGE.dll`)

Vendor DLLs and skin bitmaps are **not** redistributed; `bpmgr` loads them at runtime from
the device/SD folder. See `bpmgr/README.md` for the expected layout.

## Build

`bpmgr` targets the eVC4 / STANDARDSDK_420 ARM toolchain (not redistributable):

```powershell
cd bpmgr
.\build.ps1 -Clean   # produces dist\bpmgr.exe
```

The toolchain path is documented in `docs/device-setup-and-repro.md`.

## Research workflow (NAND access)

Reading NAND without opening the OS uses the SoC recovery mode and Rockbox hwemul 2.8.2:

1. recovery DIP -> USB `066F:3780` -> upload `hwemul.sb` (Rockbox hwemul, GPLv2, not included)
2. `python toolkit/hw/hw_recovery_upload.py upload <hwemul.sb>`
3. read pages with the 0x3A00 payload ABI: `toolkit/nand/nand_dump_run.py`

See [docs/nand-read-via-hwemul.md](docs/nand-read-via-hwemul.md). The 0x10000-ABI runner
(`nand_dump_raw.py`) is deprecated: it stalls hwemul on real hardware.

## Legal / ethical notice

- This repository is published **for interoperability research, repair and preservation**.
- Running modified firmware or unlocking a terminal may void warranties and can be restricted by law or contract in your jurisdiction. You are responsible for your own device and actions.
- No vendor firmware, bank software, DLLs, resources or user data are included. All trademarks belong to their respective owners.
- Provided **as is**, without warranty of any kind. See [LICENSE](LICENSE).
