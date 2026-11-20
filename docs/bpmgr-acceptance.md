# bpmgr 验收清单（BP500 真机）

前置：SD `\tool\` 内 bpmgr.exe + SQLITECE/MFPS/MRFID/MPOWER/MIMAGE + res 资源；设备 MSC 断开。

## A. 启动与基础
- [ ] 双击运行：全屏窗口，无严重错误；日志 `bpmgr.log` 有 start 记录
- [ ] 主界面 9 个按钮、图标显示正常；EXIT 正常退出
- [ ] 再次运行单实例提示（不重复开窗）

## B. 首次建库/管理员
- [ ] 空库启动：USERS 显示 no users；ADD USER 创建 uid=1 且带 [ADMIN]
- [ ] 非管理员已存在时，ADD USER 弹管理员指纹验证

## C. 指纹登记
- [ ] 详情页 10 指布局：左列 L-THUMB..L-PINKY，右列 R-THUMB..R-PINKY
- [ ] 点某指：进入 ENROLL，提示 press finger，状态行更新
- [ ] 按手指后成功：显示 ENROLL ok 指名+用户名；返回详情该指带 `*`，且该按钮高亮蓝色
- [ ] `fp\` 下生成对应 BMP，IMAGE 页能放大显示
- [ ] 同一用户录第二根手指成功（slot 不复用）

## D. 识别/验证
- [ ] IDENTIFY：同指识别显示 姓名+手指标签；异指显示 unknown；EVENTS 增加记录
- [ ] 详情 VERIFY：显示 score 与结果，EVENTS 增加 verify 记录

## E. RFID
- [ ] RFID READ UID：显示 4 字节 UID
- [ ] READ DATA：显示前 32 字节 hex（分 4 行）
- [ ] 详情 BIND CARD → READ UID → BIND TO USER：状态显示 card bound；详情页看到卡号

## F. 权限与危险操作
- [ ] 非管理员状态下点 DELETE/EXPORT/SETTINGS/录指 → 弹 ADMIN AUTH；非管理员手指 → access denied
- [ ] 管理员手指 → 解锁成功，操作继续；120s 后再次操作需重新验证
- [ ] DELETE 用户：红色按钮 → 确认页 → 删除后列表消失，事件保留
- [ ] 删除最后一个管理员被阻止（提示）

## G. 设置/诊断/导出/备份
- [ ] SETTINGS：UNLOCK 120/300/600 循环生效；COMPANY 键盘改名保存；LOCK NOW 立即上锁
- [ ] CLEAR FINGERS：二次确认后 `*` 全消失、模块模板清空（重新识别无匹配）
- [ ] BACKUP DB 生成 `backup\bpmgr_*.db`
- [ ] DIAG：MFPS/RFID ok、用户数/事件数/模板数合理
- [ ] EXPORT 生成 4 个 CSV，PC 上可正常打开（UTF-8）

## H. 稳定性
- [ ] 连续登记/识别 20 次无崩溃、无明显卡顿
- [ ] 运行中拔 SD 卡：提示/日志记录，重新插卡可继续
- [ ] 断电重启：DB 可打开（DIAG 正常），用户/手指/事件仍在
- [ ] 旧 `bptool.exe` 仍可运行（互不影响）

## I. 身份/资料/搜索/看图（v1.5+）
- [ ] USERS 列表显示 姓名 #8位CODE；SEARCH 输入姓名片段或 CODE 片段能过滤
- [ ] 详情 EDIT INFO：点 NAME/ID NO/DEPT/PHONE → 系统输入法弹出 → 输入 → SAVE 保存
- [ ] 改名后 CODE 不变，fp\<code>_*.bmp 文件名不变，导出仍对应同一人
- [ ] ALL IMAGES → 先显示用户列表 → 选用户 → 显示该用户全部指纹图 → 点开查看
- [ ] （管理员操作）独立模态弹窗：深色遮罩+中央面板+仅 CANCEL；管理员指纹后自动执行原操作
- [ ] ENROLL 页按手指时能实时看到指纹图（DrawImage 或回退缩放绘制）

## 已知缺口（非阻断）
- 模块模板级备份/恢复未做
- 卡片写数据未开放 UI
- EVENTS 仅最近 N 条 + 分类统计，无按日期筛选