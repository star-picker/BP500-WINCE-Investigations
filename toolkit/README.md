# toolkit — BP-500 research tooling

Python helpers for reading/backing up NAND, extracting firmware, parsing registry hives and
writing boot-path patches through the **hwemul 0x3A00 payload ABI**.

## Conventions (important)

- Run scripts **from the repository root** (paths such as `dump/`, `payload/` are relative).
- `dump/` is your local working directory for device dumps and is **not** part of this repo:
  create it yourself, e.g. `dump/nand_dump.bin`, `dump/firmware_clean.bin`, `dump/backup_blocks/`.
- `payload/payload.bin` must be built from `payload/*.c` with `payload/build.ps1`
  (a prebuilt payload binary is intentionally not shipped).
- hwemul itself (Rockbox, GPLv2) is not included; obtain/build it separately and keep it
  outside the repo. Only the host-side upload/ABI helpers live here.

## Dependency

```
pip install pyusb libusb hidapi
```

Windows: bind WinUSB to `FEE1:DEAD` (hwemul) with Zadig; recovery mode is `066F:3780`.

## NAND read (canonical)

See [../docs/nand-read-via-hwemul.md](../docs/nand-read-via-hwemul.md).

`nand/nand_dump_run.py <pages> <start> <out.bin> <payload.bin>`

The legacy `nand/nand_dump_raw.py` (0x10000 ABI) is **deprecated**: it stalls hwemul on real
hardware and requires a full power cycle to recover.

## Layout

| `reg_scan_records.py` | scan_hive_records.py | 扫 hive 值/键记录候选 |
| `reg_parse_hive.py` | parse_hive.py | hive 解析 |

## patch/（写机补丁）
| 文件 | 原文件 | 说明 |
|---|---|---|
| `patch_bootlist_explorer.py` | write_patch_matspath.py | **核心**：启动列表 `\NANDFlash\MATS\MATS.EXE` → `\Windows\explorer.exe`（等长 48B，自动备份/校验/回滚） |
| `patch_launch50_value.py` | write_patch_launch50_value.py | 写 Launch50 值（8 处，40B 等长） |
| `patch_launch50_ctlpnl.py` | write_patch_ctlpnl.py | 历史：Launch50→ctlpnl 实验脚本 |
| `sim_patch_launch50.py` / `sim_patch_ctlpnl.py` | 同名 | 生成模拟补丁镜像（dump/sim） |

## pc/（PC 端）
| 文件 | 原文件 | 说明 |
|---|---|---|
| `pc_rapi.py` | rapi.py | RAPI 客户端（本机未打通：0x80010108） |
| `pc_rapi32.ps1` | rapi32.ps1 | 32 位 PowerShell RAPI 尝试 |
| `pc_usb_monitor.ps1` | usb-monitor.ps1 | USB 设备插拔监听 |
| `pc_serial_capture.ps1` | serial-capture.ps1 | 串口抓取 |

## misc/
| 文件 | 原文件 | 说明 |
|---|---|---|
| `util_hash_all.py` | hash_all.py | 批量哈希 |
| `util_hash_dump.py` | hash_dump.py | dump 哈希 |
| `util_backup_manifest.py` | backup_manifest.py | 备份清单 |
| `util_make_core_assets.py` | make_core_assets.py | 生成 CORE-ASSETS 清单 |

## 典型命令（相对仓库根目录）
```
python toolkit/hw/hw_recovery_upload.py upload hwemul-src/dev/hwemul.sb
python toolkit/patch/patch_bootlist_explorer.py --write
python toolkit/nand/nand_verify_bootlist.py
python toolkit/nand/nand_restore_block.py --block 1473 --file dist/BP500-desktop-unlock-2026-11-16/backup/block_1473_raw_pre_matspath_0x0B820000.bin --write
python toolkit/patch/patch_launch50_value.py --value '\windows\mstart.exe' --write
python toolkit/nand/nand_dump_run.py 131072 0
```