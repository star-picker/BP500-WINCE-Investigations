# 设备当前状态与复现手册（MIAXIS BP-500 / i.MX233）

> 目的：记录可复现的硬件/开关/工具状态。改动任何一项（拨码、电池、USB）都要先确认 dump 不再需要设备。

## 1. 当前硬件状态（2026-11-16 dump 期间）
- 拨码开关（从左到右 1..8，1=ON）：**00000010**（第 7 位 ON，其余 OFF）→ i.MX233 Boot ROM USB recovery。
- 电池：**已装**（设备只有装电池才能正常开机；USB 单独供电不一定够）。
- USB：microUSB 接 PC，枚举 `VID_066F&PID_3780`（ROM recovery，HID）。
- 机身：已在不碰电池的情况下固定/装背板，dump 期间不要断电、不要拔 USB、不要动拨码。
- 已验证：这些拨码组合都进 recovery：00000010 / 10000010 / 00100010 / 00001000 / 00010000 / 00000001 / 10101001；00000110 不进。拨码与 NAND 读取无关（真正的坑是引脚复用 bank 映射）。

## 2. 从零复现步骤
1. 拨码 00000010，装电池，插 USB。
2. 确认 Windows 设备管理器出现 `066F:3780` ROM Recovery（HID）。
3. 上传 hwemul：
   `python tools\imx23_hid_upload.py upload hwemul-src\dev\hwemul.sb`
   （最后一行 "status read error" 属正常；成功后枚举 `FEE1:DEAD`。）
4. 构建 payload：`powershell -File payload\build.ps1`（clang + ld.lld，镜像 < 0x26C0，入口 0x3A00）。
5. 上传 payload：按 **≤0xC0 字节** 分块写 0x3A00（hwemul RW_MEM 的暂存区 0x3940..0x8000，>0xC0 会覆盖 payload）。
6. 写 CONTROL@0x7F00（magic 'PLDY'=0x504C4459, op, row, column, length, flags），CALL 0x3A00。
7. 读 RESULT@0x7C00（magic 'RES1'=0x31534552, stage, status, extra，debug 字符串在 +0x60），数据在 DATA_BUF=0x6000。

## 3. payload op 表（当前构建）
| op | 功能 |
|---|---|
| 0 | diag：寄存器自检 |
| 5 | **页读（当前 dump 用）**：0x00+5addr → 0x30 → 等 R/B → DMA 读 2112B 到 0x6000；CTL_LENGTH=0 读整页；RESULT+0x0C=row（完成标志），RESULT+0x200=nf（非 0xFF 字节数，0=空页） |
| 6 | READ ID（0x90）→ 4 字节 |
| 7 | 读状态字节（0x70），CTL_LENGTH 低 4 位=字节数 |
| 8 | 忙探针：READ0+0x30 后统计 R/B busy 采样 |
| 10 | 链式页读（RM 风格 4 描述符，备用） |
| 12 | CPU READ_AND_COMPARE |

## 4. 整片 dump 命令（约 1 小时）
`python tools\nand_dump_run.py 131072 0`
- 输出 `dump\nand_dump.bin`（131072 页 × 2112B = 276,824,064B）。
- 断点续跑：`... nand_dump_run.py <页数> <起始页>`（文件按绝对页偏移写入）。
- 空页（nf=0）host 端直接合成 0xFF，不搬 2KB。

## 5. 关键坑与禁止事项
- **不要 CALL 0x3940**（会立刻死机）。
- RW_MEM 单次读写 >0xC0 字节会覆盖 0x3A00 的 payload（usb_buffer=0x3940）。
- CALL 没有 status 阶段：客户端超时是正常的；用短 timeout + 轮询 RESULT 完成标志。
- i.MX23 的 PORTF 映射：真实 bank=bank/2，pin=((bank&1)<<4)|bit；CLE/ALE/RDY/WRN/RDN/CE 不在 bank1/5。
- NAND 只读：payload 至今未发过 program/erase 命令；写 NAND 必须用户明确同意。
- 设备死机：通常自动回 `066F:3780` recovery，重新上传 hwemul 即可，不用手按复位。

## 6. 产物清单
- `payload/nand_payload.c` / `payload.bin`：payload 源码与镜像。
- `tools/nand_dump_run.py`：整片 dump。
- `dump/nand_dump.bin`：raw dump（含 64B OOB/页）。
- `backup/nand_dump_256MiB_backup.bin`：完整原始镜像备份 + `backup/CHECKSUMS.txt`。
- `dump/firmware_clean.bin`：去 OOB 的 256MiB 镜像。
- `dump/CHECKSUMS.txt`：SHA256/MD5 校验值。
- `dump/dump.log`：dump 进度日志。
- `docs/device-setup-and-repro.md`：本文件。