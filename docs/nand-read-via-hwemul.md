# NAND 读取（hwemul 模式，祖先验证流程）— 权威步骤

> **不要用 nand_dump_raw.py（0x10000 ABI）！** 真机会 PIPE error 并把 hwemul 打入坏状态，必须整机断电恢复。
> 祖先跑通的是 **0x3A00 ABI**，脚本：toolkit/nand/nand_dump_run.py。

## 前置
- 设备开盖，恢复 dip = 00000010
- 断电后重新上电（清 hwemul 残状态）
- USB 接 PC，先看到 066F:3780

## 步骤
1. 上传 hwemul 固件（SB）:
   python toolkit\hw\hw_recovery_upload.py upload hwemul-src\dev\hwemul.sb
   成功后 USB 变为 FEE1:DEAD (Rockbox hardware emulater)。

2. 验证 hwemul:
   python tools\hwemul_dev.py info
   期望 version 2.8.2 / chip 0x3780 / features 0x0f。

3. 读取 NAND（0x3A00 ABI, op=5 读页）:
   python toolkit\nand\nand_dump_run.py <pages> <start_page> <out.bin> <payload.bin>
   冒烟: python toolkit\nand\nand_dump_run.py 16 0 dump2\smoke.bin payload\payload.bin
   全片: python toolkit\nand\nand_dump_run.py 131072 0 dump2\nand_dump.bin payload\payload.bin

- 第二台只用 dump2/、backup2/；第一台资产不动

## ABI 要点（0x3A00）
- payload 上传地址 0x3A00 起，每块 0xC0 字节（RW_MEM 写 >0xC0 会 STALL）
- CONTROL 0x7F00: 8×u32 = magic 0x504C4459(PLDY), op, row, col, len ...（op=5 读页）
- CALL: ctrl_transfer(0x20, 3, 0x3A00, 0)
- 结果: 0x7C0C=row, 0x7E00=非空标志, 数据 0x6000 起 2112 字节(2048 main + 64 OOB)

## 故障排查
- PIPE/IO error: 整机断电重启（重传 SB 不够），回步骤 1
- 066F:3780 不在: 检查恢复 dip/线缆/驱动
- FEE1:DEAD 不在: SB 上传失败或 hwemul 已崩

## 相关脚本
- toolkit/nand/nand_dump_run.py — 权威读取（本流程）
- toolkit/nand/nand_restore_block.py — 块恢复（同 ABI）
- toolkit/nand/nand_backup_blocks.py — 从整片 dump 拆关键块
- toolkit/patch/patch_*.py — 写补丁（同 ABI, op=2 写页）
- toolkit/nand/nand_dump_raw.py — 弃用（0x10000 ABI），仅历史参考
