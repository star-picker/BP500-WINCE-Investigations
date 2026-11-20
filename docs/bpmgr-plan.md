# BP500 指纹/RFID 多用户档案采集与管理系统（bpmgr）— 实施计划

> 旧工具 `app/tool/` 保留不动；新程序在 `bpmgr/`。

## 1. 目标与验收
在 BP500（i.MX233 / WinCE6 / ARMv5 / 320x480）交付 **bpmgr.exe**：指纹 + RFID + 多用户档案采集/识别/考勤记录/管理。界面风格：全屏大按钮；DELETE 红、BACK 黄、选中手指蓝；BACK 在最下方；只刷状态行。

验收：首启建库+管理员；非管理员管理操作需管理员指纹；每用户 1~10 指（左列左手、右列右手）；登记存图可看；识别显示姓名+手指；事件记录/筛选/导出；RFID UID+数据读取+绑卡；设置/诊断/备份；断电数据完好；旧 bptool 仍可运行。

## 2. 已核实基础
- 旧工具验证：ARM 构建链、动态加载 DLL、EnrollUser→0x478 code8、IdentifyUsers→code0x10、DeleteTemplate、slot↔用户映射、BMP 保存、局部重绘。
- MFPS 75 导出（含 FPMatch/FPSearch/FPTemplateNum/FPSetSecurLevel/FPUpChar/DownChar/GetFingerImage/GetTemplatesCount）；SQLITECE 100；MIMAGE 8（Image_LoadFromFile/Draw/GetWidth/Height/Unload）；MRFID 31。
- 0x478：1 按手指 / 2 抬起 / 3 处理中 / 5 分数 / 6 结果 / 7 图像 / 8 登记完成 / 0x10 识别 slot / 0x20 错误。
- 资源：MENUICON(440x40,11 个 40x40 图标)、MENUMASK、STATUS、BATTERY、FINGER1/2(296x201)、KEYPAD、RFID、ABOUT/COMPANY、NOTIFY.WAV。

## 3. 模块（bpmgr/src）
bp.h；main.c（UI/消息/动作）；util.c；db.c（SQLite+schema）；hw.c（MFPS/MRFID/MPOWER）；svc.c（采集状态机+0x478）；admin.c（解锁窗口）；export.c（CSV）；assets.c（MIMAGE 皮肤）；build.ps1。

## 4. 数据模型（\\SDMemory\\tool\\bpmgr.db）
meta / users(uid,name,role,dept,note,photo,created) / fingers(uid,finger,slot,image,quality,created) / cards(uid,card_uid,unique,bound_at) / events(id,ts,uid,kind,finger,score,slot) / settings(key,value)。
角色 0 用户 1 管理员；至少 1 管理员；slot=MAX+1 不复用；删用户删模板+卡，事件保留。

## 5. 功能
登记向导、1:1 比对、1:N 识别、图像保存/查看、RFID UID/数据/绑卡、用户增删改/改名键盘、管理员门禁（120s 解锁）、事件记录/TODAY 筛选/统计、CSV 导出、DB 备份、诊断、MATS 皮肤。

## 6. 交互
首页优先识别；失败给重试/新建入口；危险操作二次确认；管理员失败给提示；硬件异常不丢数据；时间异常提示。

## 7. 硬件/线程/可靠性
DLL 动态加载绝对路径优先；SEH；单 worker；可取消；打开链路 Power_Init→Power_Fps→SetMsgMainHandle→OpenDevice(115200/57600/9600)→SetUpImage(1)→SetImageType(0)，回退 FPOpenDevice(COM2/COM3)；超时；单实例；EXIT DestroyWindow；原子写；DB journal_mode=DELETE + synchronous=FULL + 事务；日志。

## 8. 阶段
P0 骨架 → P1 资源/UI → P2 db → P3 硬件 → P4 采集 → P5 权限 → P6 用户/卡片 → P7 记录/导出/备份 → P8 设置/诊断/皮肤 → P9 文档/交付。

## 9. 风险/假设
MIMAGE 缺失回退纯色按钮；SQLITECE 随包；320x480 自适应；模板容量用 GetTemplatesCount；模板备份仅同型号可用（本期不做）；数据仅本地，导出含隐私仅管理员。

## 10. 交付
bpmgr 源码+build.ps1+dist/bpmgr.exe；SD：bpmgr.exe、bpmgr.db、DLLs、res/、fp/、export/、backup/；docs/bpmgr-plan.md、docs/bpmgr-acceptance.md、bpmgr/README.md；git 提交；app/tool 原样。

---

## 交付状态（v1.1）
已交付：MATS 皮肤（图标/背景/关于图）、SQLite 档案库、多用户多手指、登记/识别/1:1 比对、管理员指纹门禁、用户增删改/绑卡、RFID UID+数据读取、事件记录/TODAY 筛选/统计、CSV 导出、DB 备份、诊断页、指纹图像保存与查看。

### 与计划偏差（安全原因收敛）
- 模块模板级备份/恢复（FPUpChar/DownChar）：参数语义未完全确认，写入有损坏模块存储风险 → 不做；以 DB+图像备份替代。
- 卡片写数据：接口已封装（HwRfidWriteCard），未开 UI，避免误写用户卡。
- 事件按人/任意日期筛选：仅 TODAY/ALL。
