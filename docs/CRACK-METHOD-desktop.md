# BP-500 桌面解锁全流程（2026-11-16 实测成功）

设备：MIAXIS BP-500（i.MX233 / STMP3780，NAND K9F2G08U0C 2Gbit，页 2048+64，块 128KB+4KB）
结果：**开机直接进入 WinCE 桌面**（任务栏 + 开始菜单 + 我的设备 + 控制面板），银行 APP 不再自动启动。

---

## 1. 硬件与进入 recovery
1. 拨码 **00000010**（第 7 位 ON），装电池，插 USB → PC 枚举 `066F:3780`（i.MX Boot ROM HID recovery）。
2. 正常启动拨码：**10100110**。
3. 本机 NAND 读写依赖 Rockbox hwemul + 自写 payload（见第 4 节）。

## 2. 关键结论（为什么之前改 Launch50 没用）
真实启动链：
```
Boot ROM → bootloader（加密，run_00/0x2C0000，熵 7.99 无字符串）
  → CE6 内核/XIP（run_04）
  → HKLM\Init\Launch50（注册表里是 \windows\mstart.exe）
  → mstart.exe（Update Tools 3.3，(C)2011，v3.3）
  → mstart 按『启动程序列表 / 自动启动』拉起 \NANDFlash\MATS\MATS.EXE（银行 APP，全屏）
```
- 实测把 Launch50 改成 explorer / 改成不存在的路径，**开机画面都不变** → 这台机器的启动流程并不以这几个 hive 副本里的 Launch50 为准（或另有覆盖），改 Launch50 是**死路**。
- 真正起作用的是 **mstart 的“启动程序列表”**：桌面版 Update Tools 里能看到「添加程序… / 删除指定 / 启用 USB 更新 / 启动程序列表 / ☑ 自动启动 / 就绪!」。
- 列表里唯一一项 `\NANDFlash\MATS\MATS.EXE` 在 clean 镜像里只出现一次：偏移 **0x0B82E819**，48 字节 UTF-16，独占一个 0x800 hive 块（0x0B82E800）。
- **把这条等长改成 `\Windows\explorer.exe`，银行 APP 就不再被拉起，explorer 起来变成桌面。**

## 3. 精确改动（唯一必须的改动）
- clean 镜像偏移 `0x0B82E819`，长度 48 字节（24 个 UTF-16 字符）：
  - 旧：`\NANDFlash\MATS\MATS.EXE`（48B，后跟 2 个 NUL）
  - 新：`\Windows\explorer.exe`（42B）+ 6 个 0x00（总长仍 48B，长度字段/结构不动）
- 物理位置：NAND 页 **94301**，块 **1473**，页内偏移 **0x19**；该块 OOB 全 0（不是 ECC，直接可写）。
- 只改这一处即可；Launch50 可改可不改（实测无影响）。

## 4. 破解步骤（从 recovery 到桌面）
### 4.1 上传 hwemul
```
python toolkit/hw/hw_recovery_upload.py upload boot/hwemul.sb
```
末尾 `status read error` 属正常；成功后设备枚举 `FEE1:DEAD`（Rockbox hardware emulater 2.8.2）。

### 4.2 写补丁
```
python toolkit/patch/patch_bootlist_explorer.py --write
```
脚本会：读回设备上的目标页并与 dump 比对 → 备份整块 64 页到 `dump/backup_blocks/block_1473_raw_pre_matspath_0x0B820000.bin` → 擦块 → 逐页 program → 逐页校验（失败自动回滚）。
成功输出：`block 1473 verify bad=0` + `DONE`。

### 4.3 只读校验（可选）
```
python toolkit/nand/nand_verify_bootlist.py
```
应显示 `page 94301 string: '\\Windows\\explorer.exe...'` 和 `OK`。

### 4.4 开机
断电 → 拔电池 → 拨码 **10100110** → 装电池 → 开机。
此时：Update Tools 窗口 + 任务栏 + explorer 桌面（银行 APP 不再起）。

### 4.5 **关键收尾：取消勾选「自动启动」**
在 Update Tools 窗口里把 **☑ 自动启动** 的勾**去掉**，然后**重启**。
之后每次开机**直接进入桌面**，不再弹出 Update Tools。
（不取消也能用，只是每次开机多一个 Update Tools 窗口，点 X 关掉即可。）

## 5. 回滚到原厂（银行 APP）
```
# 恢复启动列表路径（唯一必要回滚）
python toolkit/nand/nand_restore_block.py --block 1473 --file backup/block_1473_raw_pre_matspath_0x0B820000.bin --write
# 如果 Launch50 也被改过，写回 mstart（等长，不碰其它）
python toolkit/patch/patch_launch50_value.py --value '\windows\mstart.exe' --write
```
注意：**不要**用 `restore_original_blocks.py` 整块恢复 4 个注册表块——那样会把 matspath（block 1473）一起还原，桌面就没了。

## 6. 已验证现象
- 开机：桌面 + 任务栏（开始旗标/时钟）；开始菜单含 程序 / 收藏 / 文档 / 设置 / 运行 / 挂起。
- 我的设备：Application Data、My Documents、NANDFlash、Program Files、Temp、Windows、网络、控制面板。
- 控制面板 → 存储管理器：`DSK1: NAND FLASH SI` 256MB、PART00；`FSL USB Utility` 可切 USB 设备类（ActiveSync/MSC/RNDIS/PHDC/CDC）。
- SD 卡（32GB FAT32）插入后识别为 存储卡/SD Card，可直接跑 ARM 版 WM/CE 程序（PocketArtist、UCWEB 实测可运行）。

## 7. 失败的路线（供参考，别重复走）
1. **改 Launch50**（mstart→ctlpnl/explorer/不存在路径）：ctlpnl 卡开机画面；explorer、不存在路径开机行为都不变。
2. **eimgfs / WinCE Extractor**：镜像无 `CECE` ROMHDR（只有 2 处巧合命中），WinCE Extractor 直接 IndexError；eimgfs 需编译 32 位且目标格式不符。
3. **mstart.exe 二进制补丁**：run_04 容器每 0x800 页有 21B 页头，mstart 候选 PE 头异常，入口找不到。
4. **蒙恬笔（SIP 输入法）**：进程内 COM/DLL（`IsSIPInputMethod`/`IMEFile`/CLSID {35716243-...}），没有独立 exe 名可改。
5. **ActiveSync/WMDC**：设备枚举为 `Microsoft USB Sync`(045E:00CE)，Win 自动装 WMDC 6.1，但 RAPI 0x80010108（WcesComm 需管理员、WMDC 卡启动），不通。
6. **MSC（U 盘模式）**：Apply 后 PC 不枚举；CDC 模式枚举为 `USB Serial Device` **COM5**（VID_2504&PID_0300 Freescale），传文件改用 SD 卡。

## 8. 环境依赖与路径
- Python 3.9+、pyusb + libusb（Windows 需用 Zadig 给 `FEE1:DEAD` 绑 WinUSB）。
- 脚本默认路径 `...`；建议把包解压到 `(local workspace)`，否则改脚本里的 `sys.path` / `payload/payload.bin` / `backup/...` / `dump/nand_dump.bin` 路径与 `hwemul_ctrl.py` 的 libusb 搜索路径。

## 9. 命令速查
```
python toolkit/hw/hw_recovery_upload.py upload boot/hwemul.sb           # recovery 上传 hwemul
python toolkit/patch/patch_bootlist_explorer.py --write                    # 核心：启动列表 -> explorer
python toolkit/nand/nand_verify_bootlist.py                                    # 只读校验
python toolkit/nand/nand_restore_block.py --block 1473 --file backup/block_1473_raw_pre_matspath_0x0B820000.bin --write   # 回滚
python toolkit/patch/patch_launch50_value.py --value '\windows\mstart.exe' --write   # 仅回滚 Launch50
```

## 10. 免责声明
写 NAND 有变砖风险。本包已内置整块备份 + 失败自动回滚，但请自行确认备份文件存在、设备电量充足。