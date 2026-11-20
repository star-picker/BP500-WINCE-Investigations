# MATS / MSTART 逆向分析报告（初版，2026-11-16）

分析对象：设备 `/NandFlash/MATS/` 全套文件（SD 备份：`dump/sdcard_2026-11-16/MATS/`）。
工具：pefile（导入/导出/节表）、capstone（ARM 反汇编）、sqlite3、UTF-16/ASCII 字符串提取。

## 1. 程序组成
| 文件 | 大小 | 说明 |
|---|---|---|
| `MATS.EXE` | 301,056B | 银行主程序；PE32 ARM Thumb（machine 0x01C2），ImageBase 0x10000，Entry 0x2D8B0 |
| `MSTART.EXE` | 38,400B | Update Tools 3.3 启动器；Entry 0x31EC |
| `MFPS.DLL` | 33,280B | 指纹模块 SDK（75 个导出） |
| `MRFID.DLL` | 14,848B | RFID 读卡（31 个导出，MFRC522 系） |
| `MPOWER.DLL` | 14,336B | 电源/背光/触摸/外设电源/USB 设备类（28 导出） |
| `MIMAGE.DLL` | 6,656B | 图片解码/绘制（8 导出） |
| `MGPS.DLL` / `MGPRS.DLL` | 8,192 / 13,312B | GPS / GPRS |
| `MSERIAL.DLL` / `IMXMPI.DLL` | 4,096 / 7,168B | 串口 / MPI 模块 IO 封装 |
| `MZLIB.DLL` / `SQLITECE.DLL` | 46,080 / 269,312B | zlib / SQLite for CE |
| `CONFIG\RunConfig.dat` | 200B | 运行配置；含设备编号 `860998022005106` |
| `DATABASE\*.DB` | 640~3072B | SQLite：finger.db、musers.db、mulogs.db；config.db 非 SQLite |
| `EBOOT\EBOOT.SB` | 427,344B | i.MX SB 启动流（加密，熵 8.00） |

## 2. 硬件 API（可从自写 CE 程序直接调用）
### 2.1 指纹 `MFPS.DLL`（75 exports）
- 设备/模板：`OpenDevice`/`CloseDevice`/`CloseDeviceEx`/`LinkDevice`/`StopDevice`/`FPOpenDevice`/`FPCloseDevice`
- 图像：`GetRawImage`/`GetFingerImage(Ex)`/`CaptureImage(Ex)`/`DrawImage(Ex)`/`SaveBitmapFile`/`SetImageType`/`SetUpImage`/`FPImgData2BMP`/`FPGetImgDataFromBMP`
- 特征/模板：`GenChar`(`GenFpChar`/`GetFpCharByGen`/`FPGenChar`)/`GetFpCharByEnl`/`FPUpChar`/`FPDownChar`/`FPStoreChar`/`FPLoadChar`/`FPEmpty`/`ClearTemplates`/`DeleteTemplate`/`FPUpChar2File`/`FPDownCharFromFile`
- 匹配：`FPMatch`/`MatchOneToOne`/`MatchInDevice`/`FPSearch`/`VerifyTemplate`/`VerifyInDevice`/`VerifyUserEx`/`IdentifyTemplate`/`IdentifyUsers`
- 管理：`EnrollUser`/`EnrollTemplate`/`FPReadInfo`/`FPWriteInfo`/`FPReadParTable`/`FPSetPwd`/`FPVfyPwd`/`FPSetSecurLevel`/`FPSetPacketSize`/`FPSetBaud`/`FPSetChipAddr`/`FPGetRandomData`/`GetTemplatesCount`/`TemplateNum`
→ 国产指纹模块常见 SDK 形态：模板(Char) 可上传/下载/存模块，匹配可在模块内完成。

### 2.2 RFID `MRFID.DLL`（31 exports，MFRC522 风格）
`Rfid_Init`/`RfInit`/`Rfid_Antenna`/`PcdAntennaOn`/`PcdAntennaOff`/`PcdRequest`/`PcdAnticoll`/`PcdSelect`/`PcdAuthState`/`PcdRead`/`PcdWrite`/`PcdHalt`/`PcdReset`/`PcdConfigISOType`/`PcdValue`/`PcdBakValue`/`PcdComMF522`/`ReadRawRC`/`WriteRawRC`/`SetBitMask`/`ClearBitMask`/`CalulateCRC`，高层 `RfRead`/`RfWrite`/`Rfid_ReadCard`/`Rfid_WriteCard`/`Rfid_GetSerialNo`/`Rfid_SetPassword`。
→ 13.56MHz Mifare（SPI 挂 MFRC522）：可读卡号、扇区读写、改密码。

### 2.3 电源/外设 `MPOWER.DLL`（28 exports）
`Power_Init`/`Power_UnInit`/`Power_SetBackLigh`/`Power_BackLightSet`/`Power_BackLightGet`/`Power_SetBackLightTimeOut`/`Power_IsBackLightOn`/`Touch_Disable`/`Touch_Enabel`/`Power_Rfid`/`Power_Fps`/`Power_Gps`/`Power_Gprs`/`Power_Audio`/`Power_ResetAutoClose`/`Power_ResetLcdPClk`/`Power_SetCharger`/`Power_SetPowerState`/`Power_StateOn`/`Power_StateSuspend`/`Power_IsPowerStateOn`/`Power_CloseDevice`/`Usb_SetClientDriver`/`Usb_GetClientDriver`/`Usb_ChageDeviceID`。
→ `Usb_SetClientDriver` 即 FSL USB Utility 切换 USB 类的实现；`Power_Rfid`/`Power_Fps` 给硬件上电。

### 2.4 其它
- `MIMAGE.DLL`：`Image_LoadFromFile`/`Image_LoadFormBuffer`/`Image_Draw(Ex)`/`Image_DrawRect`/`Image_Unload`。
- `MGPS.DLL`：`Gps_Init`/`Gps_Open`/`Gps_SetReadCallBack`/`Gps_StartMonitor`/`Gps_StopMonitor`/`Gps_Close`/`Gps_UnInit`/`Get_GpsInfo`。
- `MGPRS.DLL`：`Gprs_Init`/`Gprs_OpenDialup`/`Gprs_CreateScoket`/`Gprs_LinkServer`/`Gprs_SendText`/`Gprs_SendData`/`Gprs_RunWorkMode`/`Gprs_StatusCallBack` 等（用户已确认 GPRS 不需要）。
- `IMXMPI.DLL`：`MPI_Init`/`MPI_Open`/`MPI_Read`/`MPI_Write`/`MPI_Seek`/`MPI_IOControl`/`MPI_PowerUp`/`MPI_PowerDown`——底层串口/模块协议通道。

## 3. 数据与配置
- 程序字符串给出工作目录：`/NandFlash/MATS/config/RunConfig.dat`、`TimeGroup.dat`、`linkcfg.dat`、`/NandFlash/MATS/database/{config,finger,mulogs,musers}.db`。
- `RunConfig.dat` 200B：+0x10 起 `1,1`；+0xA8 起 ASCII 设备编号 `860998022005106`；+0xBC 起 `0x000107D6`、`0x00010000`、`0x002F0012`、`0x0000000A`。
- SQLite：`TB_USERS(userid, cardsn, username, password, userstyle, identifytype, groupid, jobtype, depttype, leveltype, usetype, enroldate, expdate, remarks, finger1, finger2, photo, template1, template2)`；`TB_FINGER(userid, fp1index, fp2index, fp1bmp1..fp2bmp2)`；当前备份 0 行。

## 4. MSTART（Update Tools）逻辑
UTF-16 字符串：`Launch50`、`\NandFlash\Documents and Settings\AutoStart.dat`、`\NandFlash\FIMAT\mats.exe`、`\Windows\explorer.exe`、`explorer.exe`、`Start Default`、` USB `、`*.Exe`。
→ 读启动列表（AutoStart.dat，位于 NandFlash\Documents and Settings），按模式拉起 `FIMAT\mats.exe`（银行）或 `\Windows\explorer.exe`（桌面），另有 USB 更新模式；`Launch50` 用于自身启动关系判断。

## 5. 可以做的实验
1. 自写 CE ARM 小程序调用 `MRFID.DLL`：`Rfid_Init` → `Rfid_Antenna(1)` → `Rfid_ReadCard`/`Rfid_GetSerialNo`。
2. 调 `MFPS.DLL`：`OpenDevice` → `GetFingerImage`/`CaptureImage` → `GenFpChar` → `FPStoreChar`/`EnrollUser`。
3. `MPOWER.DLL`：`Power_Rfid(1)`/`Power_Fps(1)` 上电，`Usb_SetClientDriver` 切 USB 类。
4. 不改程序：改 `RunConfig.dat`/`LINKCFG.DAT` 通信参数，绕开 GPRS 服务器。

## 6. 风险与隐私
- `TB_USERS`/`TB_FINGER` 含指纹模板/用户资料，敏感数据勿外传（备份中为空表）。
- `EBOOT.SB` 加密，bootloader 不可直接改。
- 调硬件 DLL 前建议先备份 `\NandFlash\MATS`（已有 SD 与 `dump/sdcard_2026-11-16/` 备份）。

## 7. 工具链状态（REA）
- `dsh-rea` 插件 + 上游 `rea-agents` 正在安装/验证；REA 对 native PE 需要 **Ghidra 12.1.x + JDK 21+**（当前环境 JDK 17、无 Ghidra），所以本报告目前是 **pefile/capstone 静态三件套** 的结果，等 Ghidra 就绪可再用 REA 做反编译级分析。

## 8. 调用点静态解析（capstone，ARM 模式）
- 方法：识别 CE 导入 thunk 模式 `ldr ip,[pc,#d] ; ldr ip,[ip]`（ARM），把 BL 目标映射回导入名。
- `MATS.EXE` 命中 27 处命名导入调用（15 个 API），指纹相关集中在 0x1317x–0x1364x：
  - `mfps!SetMsgMainHandle` @0x13174、`mpower!Power_Fps` @0x1317C/0x131CC/0x133C8/0x133E8、`mfps!OpenDevice` @0x13188/0x131D8、`mfps!SetUpImage` @0x13198、`mfps!SetImageType` @0x131A0、`mfps!CloseDevice` @0x131AC、`mfps!CloseDeviceEx` @0x133C0、`mfps!EnrollUser` @0x132B0、`mfps!GenFpChar` @0x1324C、`mfps!GetFpCharByEnl` @0x13644
  - `mimage!Image_GetWidth` @0x11478、`Image_GetHeight` @0x11484、`Image_Draw` @0x114AC、`Image_LoadFromFile` @0x11CA0、`Image_Unload` @0x11F00
- **RFID（mrfid）调用没有解析出来**：其导入存在，但调用应为间接（函数指针表/寄存器 BX），需要 Ghidra/REA 反编译才能定位。
- `MSTART.EXE` 只解析出 0 个命名导入调用：它几乎只用 COREDLL 序号导入 + `WS2.send/closesocket`，逻辑很薄。

## 9. 结论（可行动）
- 想自己驱动硬件：直接 `LoadLibrary("MRFID.DLL")`/`MFPS.DLL` 调上面的导出即可；先说 `Rfid_Init`/`OpenDevice`，再上电（`Power_Rfid`/`Power_Fps`），再读卡/取图。
- 想保持银行 APP：不动它；想桌面：已解。
- 想绕 GPRS：改 `/NandFlash/MATS/config/RunConfig.dat` + `LINKCFG.DAT`（先备份）。

## 10. REA 工具链状态（2026-11-16）
- `dsh-rea@1.2.0` 已装入 web profile；上游 `rea-agents@6.5.0` 已装在 `rea-tools/`（全局 6.9.0 要求 Node ≥26.12.1，本机 26.4.0 不满足，已改用 6.5.0 + PATH shim）。
- REA MCP 工具已在会话里可用（`mcp__rea__*`）。可用 provider：`rea-artifact-graph`、`rea-dotnet-static`、`rea-pe-resources`（PE 资源解析可用）；**native provider（Ghidra）不可用** → `open_binary`/`analyze_function`/`procedure_pseudo_code` 用不了。
- Ghidra 未安装、JDK 只有 17（Ghidra 12.1 需 JDK 21+）；本机到 github.com 连接超时（下载不了 Ghidra）。要反编译需用户侧手动装 Ghidra 12.1.x + JDK21，然后设置 `GHIDRA_INSTALL_DIR` 并重启 harness。
- `MATS.EXE` 为**原生 MFC PE**（资源里全是 MFC 默认字符串），不是 .NET → 托管分析工具不适用；PE 资源解析（`inspect_pe_resources`）正常。

## 11. MATS 功能地图（从 UTF-16 字符串提取，1899 条中文串）
### 11.1 主菜单/功能
- 客户查询/管理、管理员查询、验证记录查询、系统参数设置、电源管理选项、触摸屏校准、关于本系统、管理面板、退出采集系统。
- 识别方式可选：**指纹识别 / 卡识别 / 指纹卡识别 / 卡+指纹识别 / 指纹+卡识别 / 禁用**。
### 11.2 指纹流程（与 MFPS.DLL 调用对应）
- 开启指纹模块、指纹设备未就绪、请按手指、请抬起手指、指纹验证中、验证指纹失败%d次、识别指纹失败:%d、验证成功、等待超时。
- 登记指纹模板：十指分别登记（右/左 拇指、食指、中指、无名指、小指），至少两枚；已上传/未上传、已采集/未采集状态。
- 管理员验证、服务器认证指纹、登记用户/EnrollUser、客户登记（姓名/编号/身份证/智能卡号校验：身份证 18 位、非数字错误、校验错误、重复登记）。
### 11.3 RFID/智能卡（MRFID.DLL）
- 读指纹卡、写指纹卡、读智能卡、写智能卡、请放卡、卡号:、此卡未登记、不是对应的指纹卡；流程：读指纹卡成功→开始比对指纹。
### 11.4 数据与同步
- 记录查询（姓名/编号/身份证/日期时间）、总数:%d人、删除用户（按管理员/按日期/按上传状态）、清空所有客户和管理员。
- 服务器同步：未连接服务器/已连接服务器、连接服务器失败、发送失败、重拨%d次、上传客户编号/上传状态（已传/未传）、下载管理员/客户、远程登记用户（成功/失败/超时）、网点号、机号、序列号。
- GPRS/网络：正在查找运营商、未查找运营商请确认 SIM 卡、未连上 GPRS、连接网络成功、网络套接字建立/关闭、电池将耗尽请充电。
### 11.5 其它硬件
- 电池电压、电源选项、触摸屏校准、关闭网络连接、设备将关闭（MPOWER.DLL：Power_* / Touch_* / Power_Gprs / Power_Fps / Power_Rfid）。

## 12. 结论
- MATS = 指纹考勤/客户核验终端应用：**指纹（MFPS）+ Mifare 卡（MRFID）+ GPRS 上报（MGPRS）**，数据存 SQLite（TB_USERS/TB_FINGER），界面 MFC。
- 想复用硬件：直接调 `MRFID.DLL`/`MFPS.DLL` 即可（导出完整）；想改行为：改 `config\RunConfig.dat`、`database\*.db`，或反编译 MATS 打补丁（需 Ghidra）。

## 13. Ghidra 反编译结果（2026-11-16，MATS.EXE 843 个函数）
- 环境：Ghidra 12.1.4（`tools/ghidra/ghidra_12.1.4_PUBLIC`）+ Temurin JDK 21（`tools/jdk21/jdk-21.0.13+9`）；Ghidra 的 `support/launch.properties` 已设 `JAVA_HOME_OVERRIDE`。
- 注意：**dsh-rea 的 Ghidra provider 在 Windows 上只接受 x86/x86-64 PE**，ARM PE 会被拒（`architecture_unsupported`）；所以 ARM 反编译用 Ghidra headless 直接跑：
  `analyzeHeadless <proj> <projname> -import MATS.EXE -scriptPath toolkit/ghidra_scripts -postScript DumpDecomp.java <out.c>`
- 输出：`maintainer/mats_decomp.c`（843 个函数全部反编译，含调用/字符串引用）。

### 13.1 指纹流程（MFPS.DLL）
```c
Power_Fps(1);
OpenDevice(0x1c200);        // 波特率 115200
SetUpImage(1); SetImageType(0);
SetMsgMainHandle(hwnd);
GenFpChar();                // 取特征
EnrollUser(x);              // 登记（模板/参数）
GetFpCharByEnl(...);        // 按已登记模板取特征
CloseDevice()/CloseDeviceEx();
Power_Fps(0);
```
- 状态机（FUN_00012fe4/FUN_0001332c）按 `*(int*)(this+0x14c)` 分支：1=取特征、3=登记、5/6=取图、0x22/0x23/0x24/0x25=卡/指纹卡相关、7/0x10/0x11..0x14=其它流程。

### 13.2 RFID 流程（MRFID.DLL，FUN_00014xxx）
```c
Rfid_Antenna(1);
Rfid_GetSerialNo(&serial);              // 卡序列号（4B）
Rfid_ReadCard(&serial, buf, 0x440);     // 读卡 1088 字节到 buf
// 写：
Rfid_WriteCard(&serial, buf, 0x40);     // 写 64B（模式 0x23）
Rfid_WriteCard(&serial, buf, 0x440);    // 写 1088B（模式 0x25，指纹卡）
Rfid_Antenna(0);
```
- 卡片数据缓冲：读缓冲 `this+0x15c`，写缓冲 `this+0x115c`（相距 0x1000）；首 4 字节是序列号。
- 模式 0x23=写 0x40；0x25=写 0x440；0x22/0x24=读卡/指纹卡流程。

### 13.3 数据库访问（SQLITECE.DLL）
- 直接调 sqlite3_*：`sqlite3_open16`、`sqlite3_prepare16`、`sqlite3_bind_blob`（10 个指纹模板字段 + 1 个扩展字段，对应 TB_USERS.template1/2、TB_FINGER.* 等）、`sqlite3_column_blob/text16/int/bytes16`、`sqlite3_step/finalize/close`。

### 13.4 结论
- 要复用硬件，按上面顺序调 MRFID/MFPS 即可；卡数据格式 = 1088B（0x440），前 4B 为序列号，其余为指纹卡数据区。
- 反编译产物 `maintainer/mats_decomp.c` 可用于继续定位具体业务逻辑/字符串索引。

## 14. MFPS/MRFID/MPOWER 反编译（Ghidra）
产物：`maintainer/mfps_decomp.c`（125KB）、`maintainer/mrfid_decomp.c`（60KB）、`maintainer/mpower_decomp.c`（33KB）。

### 14.1 MRFID（MIFARE 1K，MFRC522 寄存器级）
- `Rfid_Antenna(on)`：`Ordinal_496(10)`（延时/电源）→ `PcdAntennaOn`/`PcdAntennaOff`。
- `Rfid_GetSerialNo(buf)`：`PcdRequest(0x52)`（REQA）→ `PcdAnticoll`，输出 4 字节 UID。
- `Rfid_ReadCard(uid, buf, len)`：`PcdSelect(uid)` → 按扇区/块循环 `PcdAuthState(0x60, block, keyA, uid)`（keyA）→ `PcdRead(block, dst)`，16B/块顺序读取。
- `Rfid_WriteCard(uid, buf, len)`：同上，`PcdWrite(block, src)`；扇区 0 块 0 跳过（避免写坏厂商块），最多写到 0x440 字节。
- 底层：`PcdComMF522(0xC/0xE, ...)`、`ReadRawRC(reg|0x80)`、`WriteRawRC(reg&0x3f)` —— 标准 MFRC522 SPI 访问。
- 卡片布局：MIFARE 1K，16 字节/块；keys 来自 `.data` 里的硬编码（`PcdAuthState` 的 key 指针 `PTR_DAT_10003280`/`DAT_10003158`，默认全 FF 的 Mifare 出厂 key 可能性大）。

### 14.2 MFPS（指纹模块，串口 115200）
- 流程见 13.1；`OpenDevice(0x1c200)` = 115200 波特率；`SetUpImage(1)`/`SetImageType(0)` 配置图像；`GenFpChar/EnrollUser/GetFpCharByEnl` 特征与模板。
- 数据包形态：模块串口协议（0xEF 头等常量散落在代码中），`FPUpChar/FPDownChar` 上传/下载模板。

### 14.3 结论（给“改成自己的工具”）
- 只要自己的 CE 程序按 14.1/14.2 的顺序调 `MRFID.DLL`/`MFPS.DLL` 就能驱动硬件，不依赖 MATS。
- 替代 MATS 的最省事方式：写自己的 exe → 放到 `\NANDFlash\`（或 `\Windows\`）→ 把 mstart 启动列表路径改成自己的 exe（48B 字段等长/managed），银行 APP 就不再启动。