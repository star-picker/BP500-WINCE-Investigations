# NAND 布局与分区（BP-500 / K9F2G08U0C，基于 256MiB clean dump）

镜像：`dump/firmware_clean.bin`（268,435,456B），页 2048B（OOB 已剥离）。

## 已确认的结构
- **0x000000–0x100000（前 8 个 128KB 块）**：每块开头 0x0C 处都有相同 BCB/NCB 头（`STMP` + `NCB ` + `RBIN`），是 i.MX23 ROM 的冗余启动控制块（8 份）。
  - page0 头字段（小端）：`STMP`、`060F0F0F`、PageDataSize=0x800、TotalPageSize=0x840、0x40、…、`NCB `、3、2、1、1、1、5、0、0x200、6、4、8、0x30。
- **0x100000–0x2C0000**：每 128KB 块开头有一小段“load list”结构（`STMP`@+0x15、`LDLB`、`RBIL`，含 0x400000/0x408000/0x458000 等地址），其余为 0xFF → 像是按块存放的启动/加载描述表。
- **0x2C0000 和 0x22C0000**：两个 **逐字节相同** 的 512KB 固件副本（`run_00`/`run_01`），各有 10 个 MZ、1 个 STMP → 主/备 bootloader 镜像（eboot/xldr）。
- **0x4340000–0x6A30000（39.9MB，run_04）**：主 CE/XIP 镜像区，MZ×97、mscoree×7、`EBOOT`×1；开头是每块 0xFF…FC 的块头 + ARM 代码。
- **0x7C00000（run_09）**：128KB 块，数据开头 `1e 07 00 21...`，含 MZ（row 63488 即此处）。
- **0x0B760000–0x0B9A0000（2.25MB，run_12）**、**0x0B9C0000–0x0BBC0000（2MB，run_13）**：含 MZ×9/17，且 `Launch50=\windows\mstart.exe` 等注册表字符串就在 0x0B7F9159/0x0BA47959 → 注册表/文件相关分区。
- 其余小 run（0x2DC0000、0x3F40000、0x6A40000 等）为 128KB~320KB 的单独块（可能是 DBBT/日志/工厂数据）。

## 提取产物（`dump/partitions/`）
| 文件 | 偏移 | 大小 | 说明 |
|---|---|---|---|
| run_00_002C0000_00080000.bin | 0x2C0000 | 512KB | 固件副本 A（10×MZ） |
| run_01_022C0000_00080000.bin | 0x22C0000 | 512KB | 固件副本 B（与 A 相同） |
| run_04_04340000_026F0000.bin | 0x4340000 | 39.9MB | 主 CE/XIP 镜像（97×MZ, mscoree） |
| run_12_0B760000_00240000.bin | 0xB760000 | 2.25MB | 含注册表字符串（Launch50） |
| run_13_0B9C0000_00200000.bin | 0xB9C0000 | 2MB | 含 MZ×17 |
| REGIONS.txt | - | - | 全部 16 个 programmed run 清单 |

## 下一步
1. 解析 run_04（CE ROM/XIP）：找 ROMHDR/module & file 表，定位 `mstart.exe` 和 `default.hv`/`boot.hv`。
2. 解析 run_12 的注册表存储格式（可能是压缩 hive），定位 `HKLM\Init\Launch50` 实际字节。
3. 判断主/备固件副本的校验方式（BCB checksum/签名），为修改方案做准备。
