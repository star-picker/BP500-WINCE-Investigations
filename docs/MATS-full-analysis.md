# MATS / BP-500 银行 APP 完整逆向分析

> 分析对象：`\NANDFlash\MATS\MATS.EXE`（301,056B，SHA256 cc590569…）+ 同目录 9 个硬件 DLL。
> 方法：Ghidra 12.1.4 headless 反编译（843 个函数）、PE 资源解析、字符串提取、SD 备份文件分析、真机探针。
> 相关产物：`maintainer/mats_decomp.c`（全量伪 C）、`docs/decomp-modules.md`（按模块索引）、`maintainer/mfps_decomp.c`、`maintainer/mrfid_decomp.c`、`maintainer/mpower_decomp.c`。

---

## 1. 设备与启动链

| 项 | 值 |
|---|---|
| SoC | i.MX233 / STMP3780（ARM926EJ-S，ARMv5TEJ，支持 Thumb） |
| NAND | K9F2G08U0C，2048+64B 页，128KB+4KB 块 |
| 系统 | Windows CE 6.0（ROM 只读，`\Windows` 不可写） |
| 可写区 | `\NANDFlash`（FAT，含 MATS 全部程序/数据）、SD 卡 |

启动：**mstart.exe**（`\NANDFlash\MSTART.EXE`）读取 `\NANDFlash\Documents and Settings\AutoStart.dat`，
按其中启动列表决定跑 `\NANDFlash\FIMAT\mats.exe` 还是 `\Windows\explorer.exe`。
启动列表字符串在 NAND 偏移 `0x0B82E819`（48 字节，页 94301 / 块 1473，页内 0x19）。

**已实测**：把该 48B 字符串等长改成 `/Windows/explorer.exe` → 直接进桌面（破解成功，见 CRACK-METHOD-desktop.md）。
反向恢复：`toolkit/nand/nand_restore_block.py --block 1473 --file backup/block_1473_raw_pre_matspath_0x0B820000.bin --write`。

---

## 2. 程序组成与依赖

`\NANDFlash\MATS\` 目录：

| 文件 | 作用 |
|---|---|
| MATS.EXE | 主程序（MFC，PE32 ARM/Thumb 混合，machine 0x1C2） |
| MFPS.DLL | 指纹模块（串口，75 个导出） |
| MRFID.DLL | MIFARE 读卡（I2C1: 上的 MFRC522，31 个导出） |
| MPOWER.DLL | 电源/背光/触摸/USB/GPS/GPRS 电源（28 个导出） |
| MGPS.DLL / MGPRS.DLL | GPS / GPRS（8 / 13 个导出） |
| MIMAGE.DLL | 图片加载/绘制（8 个导出） |
| MZLIB.DLL | zlib 压缩（4 个导出） |
| IMXMPI.DLL | MPI 总线（10 个导出） |
| SQLITECE.DLL | SQLite 3（100 个导出） |
| CONFIG\*.dat | LINKCFG.DAT（服务器/FTP）、RunConfig.dat、TimeGroup.dat |
| DATABASE\*.DB | MUSERS.DB（用户）、FINGER.DB（指纹模板）、MULOGS.DB（验证日志）、CONFIG.DB |
| RESOURCE\*.BMP/WAV | 电池、菜单图标/掩码、状态栏、提示音 |
| PICTURE\ | 照片/背景图 |
| EBOOT\ | EBOOT.SB 等升级文件 |

MATS 依赖（导入表）：COREDLL.dll（仅按序号）、MFPS/MRFID/MPOWER/MGPS/MGPRS/MIMAGE/MZLIB/SQLITECE/IMXMPI（按名字）、MFC 相关。

---

## 3. PE 结构、资源与界面文本

- 节表：`.text` RVA 0x1000（0x38000）、`.rdata` RVA 0x39000、`.data` RVA 0x3e000（vsize 0x9aa04，极大，主要运行时缓冲）、`.pdata`、`.rsrc`。
- 资源：**29 个对话框（RT_DIALOG）**、11 组字符串表、6 图标、4 RCDATA、1 加速键、1 版本信息；**没有 RT_MENU** —— 菜单是代码动态创建（`FUN_0002476c`）。
- 主菜单 7 项（动态建，`FUN_000246f8(this,label,id,index)`）：

| index | id | 文本（原版） |
|---|---|---|
| 0 | 1 | 客户查询/管理 |
| 1 | 0 | 管理员查询 |
| 2 | 2 | 验证记录查询 |
| 3 | 3 | 系统参数设置 |
| 4 | 5 | 电源管理选项 |
| 5 | 6 | 触摸屏校准 |
| 6 | 7 | 关于本系统 |

（id 4 与 8 空缺；`FUN_000251bc` 分发器里 case 8 = 真正退出 `FUN_0001ee68`。原版把"退出"项删了，但字符串"退出采集系统"仍在 —— 这就是想加退出菜单的入口。）

**全部对话框（id → 关键文本）**：
129 登录（欢迎使用/系统登录/验证次数:/显示清屏/GPS未定位）、201 控制面板、202 确定/返回、205 关于（指纹采集终端MHv2.02/版权所有(C),2012-2016）、216 标题、238 客户查询/管理（日期/管理/显示全部/新增/删除/条件删除/修改/总数/客户/号码）、239 用户详细资料（编号/姓名/上传状态/管理员号/身份证/采集时间/采集管理员/登记管理员）、240 照片、241 输入、242 记录查询、243 记录内容（验证时间/验证类型）、244 设备模块设置（经度/纬度/定位/启用GPS/启用RFID/快速读卡/考勤前需定位）、245 系统参数配置（启用RFID/启用音频/启用全球定位/拨号连接/自动拨号上网/启用远程比对/实时上传记录）、246 网络通讯参数设置（WEB/NET/FTP 模式）、247 数据上传下载（1.下载用户资料 2.上传认证记录）、250/251 查询条件、253 网络浏览、254 提示、256 FTP参数设置、257 电源选项、258 认证成功、260/261 通讯参数设置、263 登记用户、264 用户管理（登记/删除/清除全部）、265 选择手指、266 删除用户、267 查询条件。

其他 UI 字符串（节选）：指纹流程（开启指纹模块/指纹设备未就绪/请按手指/请抬起手指/指纹验证中/验证指纹失败%d次/识别指纹失败:%d/等待超时）；十指名称（右/左 拇指、食指、中指、无名指、小指）；卡片流程（读指纹卡/写指纹卡/读智能卡/写智能卡/请放卡/卡号:/此卡未登记）；网络（未连接服务器/已连接服务器/连接服务器失败/发送失败/重拨%d次/上传客户编号/远程登记用户/网点号/机号/序列号）；电源（电池将耗尽请充电/设备将关闭）。

---

## 4. 运行时对象模型

整个 APP 就是一个大结构体（全局单例，`FUN_0003a094()` 返回指针），各页面用偏移量访问：

| 偏移 | 内容 |
|---|---|
| +0x04 | 主窗口 HWND |
| +0x14c | 指纹状态机状态（1 取特征 / 3 登记 / 5,6 取图 / 0x22-0x25 卡流程 / 7,0x10,0x11-0x14 其它） |
| +0x154 | 当前指纹采集次数 / 失败计数 |
| +0x158 | 当前流程标志 |
| +0x15c | RFID 读卡数据缓冲（0x440=1088B） |
| +0x115c | RFID 写卡数据缓冲（与 0x15c 相距 0x1000） |
| +0x138/+0x13c | 指纹流程子状态 |
| +0x148 | 指纹当前动作（1=取特征…） |
| +0x2f7c / +0xae0c / +0x12c9c | 三块 152×100 指纹原始图缓冲（镜像翻转用） |
| +0x2198 | 指纹特征模板缓冲 |
| +0x2998 | 特征长度 |
| +0x9c60 | GPRS 拨号上下文 |
| +0xa13c/+0xa140/+0xa144/+0xa148 | GPRS 连接状态/重试计数 |

---

## 5. 启动与登录流程

`WinMain → FUN_0003c7c4`（CoInitialize → 建主窗口 → `FUN_0003c714` 登录 → 主循环）。

`FUN_0003c714`：初始化登录上下文 `FUN_0003c3ac` → 弹对话框 129 `FUN_0003c4b4`（`DialogBoxParam` + 登录对话框过程指针 `0x15cb0` 的 MFC 封装）→ 返回 0 失败；非 0 则 `Ordinal_266`（隐藏登录窗）→ `FUN_0003a470` 进入业务 → 结束时 `FUN_0003c6a4`/`FUN_0003a6b4` 清理。

**登录校验在 MFC 对话框类的 OnOK 里**（运行时类 `FUN_00015c00(DAT_00015d2c)` 查表），校验数据来自数据库：
- 通过 `FUN_000397d8(app, userid, 0)` 载入用户记录（SQL：`SELECT * FROM TB_USERS WHERE userid = '%s'`，字符串位于 RVA 0x3bbf0）。
- 密码字段（`password`）读入 app+0xcc（`Ordinal_61` = strcpy）。
- 数据库为空（出厂/清除后）→ 无管理员 → 登录失败，只能看主界面；这也是我们做 DB 注入时崩溃的原因（photo/template 等列若为 NULL，strcpy(NULL) 崩）。

---

## 6. 业务流程

### 6.1 指纹（MFPS.DLL）
关键序列（MATS 实测调用顺序，见 `FUN_00012fe4` 行 1391+）：
```c
SetMsgMainHandle(hwnd);      // MFPS 内部线程把消息 Post 到该窗口
Power_Fps(1);                // MPOWER：给指纹模块上电
r = OpenDevice(0x1c200);     // 115200，内部固定打开 "COM3:"，重试 5 次
if (r == 0) CloseDevice(); else { SetUpImage(1); SetImageType(0); }
...
GenFpChar();                 // 异步：内部 CreateThread 采集+生成特征
GetRetMsg()/GetWorkMsg();    // 轮询状态/结果消息（0xFFFFFFFF=空）
GetRawImage(buf,&len);       // 取原始图：152×100，len=0x3B60=15200
DrawImage/绘制缩放；CloseDeviceEx(); Power_Fps(0);
```
- 模板登记：`EnrollUser(参数)`；模板提取：`GetFpCharByEnl(buf,&len)`；模板比对由 MATS 自己实现（`FUN_0003f64c` 比对、`FUN_0003f6c0` 决策），不用 MFPS 的 IdentifyUsers。
- 十指登记：每指 ∈{右/左×拇/食/中/无名/小}，至少两枚；模板存 `TB_FINGER` 的 `fp1bmp1/fp1bmp2/fp2bmp1/fp2bmp2` 四个 BLOB + `fp1index/fp2index`。

### 6.2 RFID（MRFID.DLL，MIFARE 1K + MFRC522）
```c
Power_Rfid(1);              // 可选，MATS 在流程里按需调用
Rfid_Init();                // 打开 "I2C1:"，配置 MFRC522 寄存器
Rfid_Antenna(1);
Rfid_GetSerialNo(&uid4);    // PcdRequest(0x52) + PcdAnticoll → 4 字节 UID
Rfid_ReadCard(&uid, buf, 0x440);   // 逐扇区 PcdAuthState(0x60, keyA) + PcdRead
Rfid_WriteCard(&uid, buf, 0x40);   // 写 64B（模式 0x23）
Rfid_WriteCard(&uid, buf, 0x440);  // 写整卡（模式 0x25，指纹卡）
Rfid_Antenna(0);
```
- 底层：`PcdComMF522(0xC/0xE,…)`、`ReadRawRC(reg|0x80)`、`WriteRawRC(reg&0x3F)`（标准 MFRC522 寄存器访问）。
- 卡片数据布局：MIFARE 1K，16B/块；读缓冲 app+0x15c，写缓冲 app+0x115c，首 4B 为 UID。密钥为硬编码 KeyA（`.data` 中指针，出厂默认可能是全 FF）。

### 6.3 用户/记录/登记
- 登记用户对话框 263：用户编号/姓名/类型/识别类型/日期/经纬度/密码/智能卡/指纹采集。
- 入库 SQL（RVA 0x3b828）：`INSERT INTO TB_USERS VALUES('%s','%s','%s',...,?,?,?,?,...)`（后 11 个为 BLOB 占位）。
- 查询：`SELECT * FROM TB_USERS`、`WHERE userid='%s'`、`WHERE sfid='%s'`；
- 删除：按 userid / sfid / userstyle / leveltype / 日期 / 经纬度组合（见字符串 RVA 0x3ad08–0x3b328）。
- 修改：`UPDATE TB_USERS SET %s = %d WHERE userid = '%s'`。
- 验证记录：`MULOGS.DB`（记录内容对话框 243：编号/姓名/用户类型/身份证/验证时间/验证类型/管理员）。

### 6.4 网络/服务器（MGPRS/MGPS + LINKCFG）
- 状态机 `FUN_0001ec3c`：处理 0x2000（连接成功）/0x2001（断开）→ 关闭拨号、重试 3 次 → `Gprs_OpenDialup(app+0x9c60,0)`。
- 上传/下载：对话框 247；WEB/NET/FTP 三种模式（对话框 246）。
- 配置明文（`CONFIG/LINKCFG.DAT`，1560B，UTF-16）：
  - 0x0344 `58.251.13.160`（服务器1）
  - 0x03AE `210.17.197.75`（服务器2/FTP）
  - 0x03D8 `ocretticoftp`（FTP 用户）
  - 0x03F8 `70mr3bg1nu`（FTP 密码）
  - 0x0418 `/web/mat/`（上传目录）
- 我们已验证可等长改成 `127.0.0.1` 并清零账号密码（配置文件在可写区，用 SD 换即可）。

### 6.5 电源/触摸/GPS/USB
MPOWER 导出：`Power_Init/Power_UnInit/Power_Fps/Power_Rfid/Power_Gprs/Power_Gps/Power_Audio/Power_BackLight*/Power_SetPowerOption/Power_StateSuspend/Touch_Enabel/Touch_Disable/Usb_SetClientDriver/Usb_ChageDeviceID` 等，全部通过 CreateFile + DeviceIoControl 操作电源驱动。

---

## 7. 数据库层

SQLITECE.DLL 直接调用（MATS 内 30 个函数引用 sqlite3_*）：`sqlite3_open16/close/prepare16/step/finalize/column_count/column_name16/column_type/column_text16/column_int/column_bytes16/column_blob/bind_blob`。

### TB_USERS（MUSERS.DB）
```sql
CREATE TABLE TB_USERS(
 userid CHAR[16] PRIMARY KEY ASC, cardsn CHAR[32], username CHAR[24], password CHAR[16],
 userstyle INTEGER, identifytype INTEGER, groupid INTEGER, jobtype INTEGER, depttype INTEGER,
 leveltype INTEGER, usetype INTEGER, enroldate DATE, expdate DATE, remarks VARCHAR(100),
 finger1 INTEGER, finger2 INTEGER, photo BLOB, template1 BLOB, template2 BLOB)
```
### TB_FINGER（FINGER.DB）
```sql
CREATE TABLE TB_FINGER(userid CHAR[16] PRIMARY KEY ASC, fp1index INTEGER, fp2index INTEGER,
 fp1bmp1 BLOB, fp1bmp2 BLOB, fp2bmp1 BLOB, fp2bmp2 BLOB)
```
（出厂 MUSERS.DB/FINGER.DB 均 0 行，MULOGS.DB 空文件，CONFIG.DB 不是 SQLite。）

---

## 8. 硬件 DLL 接口手册（自研工具可直接用）

所有导出都是**按名字**（PE 导出表带名字），用例见 `app/tool/main.c`。

**MRFID.DLL**（31）：`Rfid_Init/Rfid_Antenna/Rfid_GetSerialNo/Rfid_ReadCard/Rfid_WriteCard/Rfid_SetPassword`，底层 `PcdReset/PcdRequest/PcdAnticoll/PcdSelect/PcdAuthState/PcdRead/PcdWrite/PcdComMF522/ReadRawRC/WriteRawRC/PcdAntennaOn/PcdAntennaOff`。
**MFPS.DLL**（75）：`OpenDevice(baud)/CloseDevice/CloseDeviceEx/SetUpImage/SetImageType/GenFpChar/GetRawImage(buf,&len)/GetRetMsg/GetWorkMsg/SetMsgMainHandle/EnrollUser/GetFpCharByEnl/GetTemplatesCount/DrawFingerImage/FPImgData2BMP/FPUpChar/FPDownChar/…`
**MPOWER.DLL**（28）、**MGPRS.DLL**（13）、**MGPS.DLL**（8）、**MIMAGE.DLL**（8）、**MZLIB.DLL**（4）、**IMXMPI.DLL**（10）、**SQLITECE.DLL**（100）——详见 `maintainer/dll_exports` 记录或反编译注释。

---

## 9. 已验证的真机现象与踩坑记录（重要）

1. **DP 破解**：mstart 启动列表 48B 等长改 `/Windows/explorer.exe` → 直接进桌面（已验证）。
2. **文件替换管线**：`\NANDFlash\MATS` 是 FAT 可写，SD 卡换文件即可改 MATS（已验证：改字符串后菜单文字变化）。
3. **数据库注入会崩**：MUSERS.DB 插入行若 photo/template 为 NULL → `strcpy(NULL)` 崩溃；改空字符串仍崩（说明登录校验路径还有其它假设），未完全解决。
4. **MFPS 的 .data 访问违例（0xC0000005）**：真机探针显示
   - `OpenDevice(115200) = 1`（模块打开成功）
   - `GenFpChar() = 1`（开始采集成功）
   - `GetRawImage(buf,&len) = 0, len=15200`（能取到 152×100 原始图尺寸）
   - 但 `SetMsgMainHandle()`、`SetUpImage()`、`SetImageType()` 三个**只是写 .data 全局变量**的导出，调用即 0xC0000005（AV）。
   - 复现于：静态导入 + 动态 GetProcAddress 两种方式；把 MFPS.DLL 的 `.data` 从"文件 0x200 / 虚拟 0x13100"补成完整文件数据（111KB）后仍然 AV。
   - 结论：**不是我们调用方式的问题，而是该 MFPS 实例的 .data 在 CE6 下不可写/未映射**（具体机制待查：可能 CE6 对该 DLL 的 section 属性/加载方式与 CE5 不同）。这也解释了为什么 `SetMsgMainHandle` 不了 = MFPS 内部线程无法回传消息。
5. **指纹图像获取的正确姿势**：不需要 SetUpImage/SetImageType；`GenFpChar()` + `GetRawImage()` 已可用（152×100、15200B，用 256 色灰度 DIB StretchDIBits 缩放显示）。
6. **CE 工具链可用**：eVC4 的 `clthumb/link` + STANDARDSDK_420 的 `coredll.lib`（Armv4i）能编出 CE6 能跑的 Thumb PE（demo/exe 已验证）；注意 `GetProcAddress` 要用 `GetProcAddressW`，`ExitProcess` 宏要用 `TerminateProcess((HANDLE)-1,0)` 替代。
7. **RFID 未通**：`Rfid_Init` 打开 `I2C1:`；真机 `Rfid_GetSerialNo` 一直失败（八达通/交通联合卡无应答）。RC522 版本寄存器读回 0，说明 SPI/I2C 通讯未建立或模块未上电；八达通本身是 13.56MHz ISO14443-A，理应可读；行李条是 UHF，读不到正常。
8. **退出菜单**：菜单在 `FUN_0002476c` 动态创建；`FUN_000251bc` 的 case 8 是退出 `FUN_0001ee68`；原版删了第 8 项。加回方法：改最后一项的 label 指针为 0x4A814（"退出本工具"）并把它 id/r2 改成能落到 case 8 的值（需确认分发参数是 id 还是 index）；该实验性补丁（v3/v5test）已做出但未真机验证。

---

## 10. 自研工具建议架构

1. 部署：`\NANDFlash\MATS\bptool.exe`（与硬件 DLL 同目录，静态导入即可解析）。
2. 启动：mstart 启动列表改成 48B 内的路径（如 `/NANDFlash/MATS/bptool.exe` 超 48 字节，需短名 `/NANDFlash/BP.EXE`），或从桌面图标启动。
3. 指纹：`Power_Fps(1)` → `OpenDevice(115200)` → `GenFpChar()` → 轮询 `GetRetMsg/GetWorkMsg` → `GetRawImage` → StretchDIBits 显示；登记用 `EnrollUser/GetFpCharByEnl` + 自写比对（MATS 的 `FUN_0003f64c` 可参考）；避免调用会 AV 的 SetUpImage/SetImageType/SetMsgMainHandle（除非找到 CE6 兼容办法）。
4. RFID：`Power_Rfid(1)` → `Rfid_Init()` → `Rfid_Antenna(1)` → `Rfid_GetSerialNo` → `Rfid_ReadCard/WriteCard(0x440)`；需先解决 I2C1/模块上电（下一步：用 MRFID 的 `ReadRawRC(0x37)` 诊断——现因上述 .data 问题也可能 AV）。
5. 数据库：直接静态链接 SQLITECE.lib 调 sqlite3_*，自建简化 schema（userid/name/card/template1/template2/photo）即可。
6. UI：Win32 + GDI（已验证可用），全屏窗口 + 大按钮 + 列表；字体用 `GetStockObject(SYSTEM_FONT)`。

---

## 11. 未解问题清单

1. MFPS .data AV 的根因（CE6 加载器差异？）——决定能否使用 SetUpImage/SetMsgMainHandle/GetRetMsg 等；目前只能靠 `GetRawImage`。
2. RFID 无应答：I2C1 打开结果、RC522 版本寄存器、模块供电 GPIO 需实测。
3. 登录校验的精确算法（MFC 对话框 OnOK + 密码比对方式），以及数据库行需要哪些字段才不崩。
4. mstart 启动列表是否支持带路径的 exe（48B 限制）。
5. MATS 的 MFC 消息分发（菜单 id/index → 页面）未完全厘清，影响加"退出"项。

---

## 12. 指纹模块故障的最终定位（2026-11-16 晚）

真机探针（probe v9，SEH 捕获）在**原版 MFPS.DLL** 下得到：

```
1 SetMsgMainHandle  -> EXC C000001D (非法指令) addr=0x00011060（我们自己的 exe 里）
2 Power_Fps         -> ok
3 OpenDevice        -> ret=0
```

对照 MFPS.DLL 的全局变量地址（从 .text 字面量池解析）：

| 导出 | 写入目标 VA | 所在区域 | 结果 |
|---|---|---|---|
| GenFpChar | 0x100090B0 | .data 文件数据区（RVA 0x90B0，raw 0x9000..0x9200） | 正常（返回 1） |
| SetMsgMainHandle | 0x1001C05C | .data 尾部未初始化区（RVA 0x1C05C） | 故障 |
| SetUpImage | 0x1001C068 | 同上 | 故障 |
| SetImageType | 0x1001C06C | 同上 | 故障 |

MFPS.DLL 的 `.data`：VirtualSize = 0x13100，但 SizeOfRawData 只有 **0x200**。
CE6 下这段未初始化尾部似乎没有被按可写页提交，任何写入都 0xC0000005；早期探针还观察到 AV 码。
尝试过两种修复（均未成功）：
1. 把 .data raw 数据搬到文件尾部并扩到 78KB —— 加载后 OpenDevice 变 0（补丁破坏 DLL）。
2. 原地插入零扩展 .data raw 并把后续节整体后移 —— 同上，且出现非法指令。

**结论（目前）**：这台 CE6 设备上的 MFPS.DLL 是 CE5 时代构建，其"图像参数/窗口句柄"全局变量落在未提交的 .data 尾部，
导致 `SetUpImage/SetImageType/SetMsgMainHandle` 不可用；而 `GenFpChar/OpenDevice/GetRawImage`（写低区 .data）可用。
银行 APP 自身在真机上打开指纹页也很可能同样崩（用户从未通过登录，未验证）。
后续可行方向：
- 用不依赖这些全局变量的 MFPS 导出（如 `FPUpImage/FPGetImage/FPGenChar/FPUpChar` 这些显式传 buffer 的接口）绕开；
- 或在 MFPS 里把这些全局指针字面量改到低 .data 空位（连同所有读写该地址的代码一起改），风险中等；
- 或放弃指纹图像，只做"取特征/比对"（GenFpChar + GetFpCharByEnl/EnrollUser 路线，仍需实测）。

---

## 13. MFPS → APP 消息协议（关键发现）

MATS 的窗口过程处理自定义消息 **0x478**（`FUN_000119d8` 分支，行 2865）：

```c
else if (param_3 == 0x478) {
    FUN_00013434(param_1, 0x478, param_4, param_5);   // param_4=wParam=code, param_5=lParam=payload
}
```

`FUN_00013434` 按 `code` 分支（行 1706–2240）：

| code | 含义（据分支内调用推断） | MATS 处理 |
|---|---|---|
| 1 | 请按手指 | 显示提示，超时 5000ms |
| 2 | 请抬起手指 | 更新提示 |
| 3 | 采集/流程状态 | 隐藏控件，更新提示 |
| 5 | 比对结果 | param≠0 成功 / 0 失败 |
| 6 | 登记/验证结果 | 取模板 `GetFpCharByEnl(app+0x2198,&len)`，写库 |
| **7** | **图像就绪** | `DrawImage(hdc,…)` + `FUN_00035e10(app+0x2f7c)` → 内部调用 `GetRawImage()` 取 152×100 原图并做行镜像，然后重绘 |
| 8 | 其它状态 | — |
| 0x10 | 识别结果（param=用户 ID） | 查数据库 `FUN_000381f4/FUN_000397d8`，显示用户信息 |
| 0x20 | 错误/超时 | 提示错误 |

**结论**：正确的取图流程是
1. `SetMsgMainHandle(hwnd)`（必须，MFPS 用这个窗口发 0x478）
2. `Power_Fps(1)` → `OpenDevice(115200)` → `SetUpImage(1)` → `SetImageType(0)`
3. `GenFpChar()`
4. 窗口过程收到 **0x478 code=7** 时调 `GetRawImage(buf,&len)` 拿 152×100 灰度图，自己缩放绘制（MATS 用 `Image_Draw`/自绘，我们用 StretchDIBits）

我们在 `app/tool/main.c` 里已按此实现（ARM 编译 + 动态加载 DLL + 消息 0x478 处理 + 文件日志）。

---
