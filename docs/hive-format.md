# CE Registry 记录格式分析（BP-500 固件）

数据来源：`dump/firmware_clean.bin`；分析脚本 `tools/scan_hive_records.py`、`tools/parse_hive.py`；结果 `dump/hive_records.json`。

## 1. 结论摘要
- 镜像里没有 NT 风格 `regf/hbin`；CE 的注册表以**自描述记录**形式明文存放（object store 的 system.hv/user.hv 与 NK 内嵌副本）。
- **值记录（value record）格式已确认**：
  ```
  offset 0x00: 12 字节 记录头（含义未完全解出；疑似 hash/时间戳/父引用，值随记录变化）
  offset 0x0C: u16 dataLen       ; 数据字节数
  offset 0x0E: u16 (type<<8)|nameLen ; type=2 表示 REG_SZ
  offset 0x10: name (UTF-16LE, nameLen 个字符)
  offset 0x10+2*nameLen: data (dataLen 字节)
  记录总长 = 16 + 2*nameLen + dataLen
  ```
- **键记录（key record）**：同样是 16 字节头，尾字段是 `u16 nameLen` + `u16 type`（例如 Software: nameLen=8,type=2；Microsoft: 9；Internet Explorer: 17；TypedURLs: 9；Windows: 7），头前 12 字节疑似父/子索引或 hash；键记录之后还有 12 字节左右的附加字段（子键/值索引），因此键记录总长不能仅由 nameLen 推出。
- 值记录是**顺序、变长**排列：相邻 Launch50 记录起点差 0x44 = 16 头 + 16 name + 40 data。

## 2. Launch50 的全部值记录（扫描结果）
| 记录起始 | dataLen | type | nameLen | 数据 |
|---|---|---|---|---|
| 0x0B7F9127 | 40 | 2 | 8 | `\windows\mstart.exe` (NUL) |
| 0x0B8218C3 | 40 | 2 | 8 | 同上 |
| 0x0B8240C3 | 40 | 2 | 8 | 同上 |
| 0x0B8370C3 | 40 | 2 | 8 | 同上 |
| 0x0B9CB0C3 | 40 | 2 | 8 | 同上 |
| 0x0B9CE0C3 | 40 | 2 | 8 | 同上 |
| 0x0BA47927 | 40 | 2 | 8 | 同上 |

（此前按字符串找的 8 个值起点里有一个属于邻近不同记录布局；以本表 7 个记录头为准。）

## 3. 改成 explorer.exe 的可行性
- `\windows\explorer.exe` = 21 字符 = 42 字节（无 NUL）或 44 字节（含 NUL）；当前 dataLen=40。
- 要写入 42/44 字节必须改 dataLen 并把**同一条 hive 块内后续记录整体后移**，否则记录错位。
- 风险点：
  1. 键记录头里的 12 字节字段含义未完全解出，若包含块内偏移/索引，后移会破坏引用；
  2. object store 的目录/卷（default.vol）可能对 hive 文件有大小/校验字段；
  3. 整块 64 页重写时需保持 OOB（该分区 OOB 为全 0x00）与块头一致。
- 因此**不建议**直接硬改长度；优先寻找“块尾 padding 足够 + 无后续记录”的副本，或改 object store 的 AutoStart.dat / 二进制补丁 mstart。

## 4. 未完成部分（下一步）
1. 键记录 12 字节头的语义（父/子索引？hash？）——决定后移是否安全。
2. object store 目录（96B 条目）与簇链 → 定位 AutoStart.dat 内容（疑似 260B）。
3. mstart.exe 候选（0x06718105）PE 头异常，需确认是加壳/XIP 特殊格式后才能打补丁。
## 5. 补充证据（记录头是确定性的，不是偏移）
- 同名键记录在不同 hive 副本中的 12 字节头**完全一致**：
  - Software: `df 00 00 20 03 00 00 00 00 00 00 00`
  - Microsoft: `0c 00 00 20 06 00 00 00 00 00 00 00`
  - Internet Explorer: `43 00 00 20 05 00 00 00 00 00 00 00`
  - TypedURLs: `59 00 00 20 00 00 00 00 00 00 00 00`
  - Windows: `04 00 00 00 07 00 00 00 00 00 00 00`
- 7 个 Launch50 值记录头也完全一致：`00 00 5a 00 00 00 ad 12 00 20 01 00`。
- 说明这些头字段（如 0x200000df）是**确定性的 hash/ID**，不是块内偏移 → 记录整体后移 2 字节**不会破坏引用**（至少这部分不会）。

## 6. hive 容器
- 每条 hive 数据的物理块开头有 16 字节块头，例如 Launch50 所在块：`0x0B7F9000: 89 03 00 ac ff ff 02 ff db f3 0d c2 71 80 52 5d`（结构类似 binfs：size/标志/hash）。
- 记录紧跟在块头后面，块尾到下一个块头之间是否有 padding 需要逐块确认；若有足够 padding，可把该 hive 的记录整体后移 2 字节而不跨块。
- 块头里的 8 字节 hash 是否被 CE 校验仍未确认（ctlpnl 实验改了数据未改 hash，设备仍能读到注册表并卡启动 → 可能不校验，或校验失败只影响该块）。
