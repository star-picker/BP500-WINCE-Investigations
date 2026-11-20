# bpmgr — BP500 档案采集管理系统

独立新程序（与旧 bptool 完全隔离）。旧工具在 `app/tool/`，**未改动**。
设计/计划：[docs/bpmgr-plan.md](../docs/bpmgr-plan.md)　验收清单：[docs/bpmgr-acceptance.md](../docs/bpmgr-acceptance.md)

## 功能（v0.9）
- **MAIN**：IDENTIFY / USERS / RFID CARD / EVENTS / EXPORT / SETTINGS / DIAG / INFO / EXIT（彩色大按钮 + MATS 图标）
- **USERS**：列表（ADMIN 标记）、ADD USER、进入详情
- **DETAIL**：10 指网格（左列左手、右列右手、拇指→小指，已录 `*`）、VERIFY、LAST IMAGE、RENAME、BIND CARD、DELETE(红)、BACK(黄)
- **ENROLL**：按手指登记（0x478 全流程），成功后蓝标停在该指，BMP 存 `fp/`
- **IDENTIFY**：1:N 识别，显示 姓名+手指+slot，写事件
- **VERIFY**：1:1 比对，显示分数，写事件
- **RFID CARD**：READ UID、READ DATA（扇区前 32 字节 hex）
- **BIND CARD**：读 UID 并绑定到当前用户（重复卡替换/拒绝由 UNIQUE 约束保证）
- **EVENTS**：最近记录 + 分类统计 + TODAY/ALL 筛选 + EXPORT CSV
- **EXPORT**：`export\users.csv / fingers.csv / cards.csv / events.csv`（UTF-8 BOM，原子写）
- **USERS**：列表显示 姓名 #CODE，SEARCH（姓名/CODE），ADD USER，ALL IMAGES（先选用户再看图）
- **EDIT INFO**：姓名/身份证/部门/电话，系统输入法（SIP）编辑；code=8位随机hex 唯一外部标识
- **SETTINGS**：解锁超时(120/300/600s)、公司名（键盘）、BACKUP DB、CLEAR FINGERS(管理员+确认)、LOCK NOW
- **DIAG**：MFPS/RFID 状态、用户数、事件数、管理员锁、管理员数、模块模板数
- **IMAGE**：152×100 指纹图放大显示
- **皮肤**：MIMAGE 加载 MATS 资源（ABOUT/COMPANY/FINGER/RFID/KEYPAD + 11 个菜单图标）
- **权限**：首位用户自动管理员；管理操作需管理员指纹（120s 解锁窗口）；禁止删最后管理员
- 单实例、UTF-16 日志、状态行局部重绘、SEH 包裹硬件调用

## 构建
```powershell
.\build.ps1 -Clean
```
输出 `dist\bpmgr.exe`（ARM / WinCE，eVC4 clarm + Armv4）。

## 部署（SD）
`\tool\` 下需要：
- `bpmgr.exe`
- `SQLITECE.dll` `MFPS.dll` `MRFID.dll` `MPOWER.dll` `MIMAGE.dll`
- `res\`：`ABOUT.JPG COMPANY.JPG FINGER1.BMP FINGER2.BMP RFID.JPG KEYPAD1.JPG` + `res\icons\icon00..10.bmp`

设备路径：`\\SDMemory\tool\bpmgr.exe`。

## 运行数据
- DB：`\\SDMemory\tool\bpmgr.db`
- 指纹图：`\\SDMemory\tool\fp\<uid>_<finger>.bmp`
- 导出：`\\SDMemory\tool\export\*.csv`
- 备份：`\\SDMemory\tool\backup\bpmgr_YYYYMMDD_HHMM.db`
- 日志：`\\SDMemory\tool\bpmgr.log`

## 身份与导出约定
- users.code：8 位随机 hex，唯一外部标识；改名不影响任何关联
- 指纹图文件名：fp\<code>_<finger>.bmp（旧 fp_<uid>_<finger>.bmp 启动自动迁移）
- CSV 导出均以 code 关联（users/fingers/cards/events）

## 最终版本
- 当前交付版本：**v1.27 portable**（全部路径相对 exe 目录，可从 SD 或 \NANDFlash\Tool 运行；TPL 备份已移除）
- 二进制程序集压缩包：`dist/bpmgr-v1.27-portable-release.zip`（v1.26 老包仍在 dist/）
- 卡上部署：`\tool\bpmgr.exe`（94,720B，SHA256 `2e00b784…`）

## 已知限制
- 模块模板级备份/恢复（FPUpChar/DownChar）暂未开放：该 API 参数语义未完全确认，贸然写入有损坏模块存储风险；当前备份=数据库+图像，换机需重新录指。
- 卡片仅支持读写 UID/读取数据；写卡接口已封装（`HwRfidWriteCard`），未做 UI（避免误写）。
- 识别/验证结果码依赖模块固件，score 为模块返回值，仅作参考。