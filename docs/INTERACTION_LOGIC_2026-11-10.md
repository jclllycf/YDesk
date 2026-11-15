# YDesk 操作逻辑修复候选 — 2026-11-10

状态：用户“进行更新替换”后，已替换本机 YDesk 主程序并正常重启。已验证运行版本、启动日志和设置/固定项哈希；屏幕交互与灰块恢复仍待实际验收。配套 Windhawk 模块未更新。

## 当前桌面与外观边界

- 更新前实际版本为 `420CD38E89FF6624313E605073796C3864A71BE2C16EDBED78E974C46479ABBC`；本次替换后为 `240B6EB454DED48CF2ED64117C86B65E36CC19964F946BFE78E771128D338EC2`，已核对正在运行的安装路径和哈希。
- 本轮候选为 `.local/interaction-2026-11-09/candidate/ydesk.exe`，SHA-256 `240B6EB454DED48CF2ED64117C86B65E36CC19964F946BFE78E771128D338EC2`。
- 用户要求保留初版果冻。候选的 Dock 默认引擎为 `field`，保留显式配置覆盖；没有修改 Studio/Field shader。升级玻璃外观继续交给 Claude。
- 用户随后报告 Dock 灰色方块，截图确认。旧版和候选的独立 Shell 图标探针均成功读取当前 11 个固定应用及下载目录。尚不能据此确认旧进程灰块的具体原因。
- 仅通过现有程序的 `--quit` 正常退出并重启旧版；没有强制终止 Explorer、安装 Windhawk 更新或修改设置。重启前后 exe/settings.ini/dock.tsv 哈希一致。视觉恢复仍待用户确认。
- 当前固定列表含 Claude 和 Claude Magpie；本轮未添加、删除或撤销这两项。

## 候选行为

| 请求 | 已实现 | 验收边界 |
|---|---|---|
| Apps 首次点击闪退/闪关 | 打开前关闭 Start；失焦延后复核；忽略无对应按下的松开事件；重开取消旧隐藏定时器 | 独立窗口回归；真实 Dock 单击仍待安装后检查 |
| Apps 默认桌面快捷方式 | 默认桌面应用页，应用快捷方式平铺；文件/文件夹按类型虚拟收纳 | 不移动源文件 |
| 系统扫描软件另页 | 所有应用页保留自动分类 | 分类来自现有目录分类规则，不是 Windows 自带分类服务 |
| 用户自定义收纳 | 右键创建、改名、解散、移入/移出、前移/后移；独立 TSV 原子保存 | 支持两页各自配置；不是物理文件夹操作，也未实现拖放合并 |
| 图标统一 | Dock/Apps/Start 共用 Shell 图标解析；优先 AppsFolder；去除人为白底板；框状 jumbo 图标使用原生小尺寸 | ChatGPT 256px 白色标志、ImDisk 48px 实测像素一致；用户参考图用于样式选择，没有裁剪截图冒充图标资产 |
| 固定应用不重复 | 窗口/进程 AppUserModelID 匹配；保留浏览器配置隔离；固定应用的最小化文档不重复进入右侧栏 | 匹配测试通过；真实布局待安装验收 |
| Dock 右键 | 最近/常用项目、应用启动、固定/取消、窗口切换/关闭；Shift 右键原生窗口菜单；空白处任务管理器/任务栏设置 | 应用自定义 Jump List Tasks/分类尚未完整接入，**不能声明完全等同 Windows 任务栏菜单** |
| 最近项目启动参数 | IShellLink 的参数、工作目录和显示方式保留 | 内存 ShellLink 回归；未启动真实项目 |
| 多余托盘图标 | 仅过滤音量/电源 GUID 显示项，保留 Bluetooth/安全移除、应用托盘回调 | 两张截图与实时 GUID 的对应仍需安装后确认；没有按 Explorer 名称粗暴删除 |
| Win+A/N 鼠标一致性 | 状态栏使用对应原生快捷键入口；去掉全局 700ms 点击抑制，改为同一次按下的防重开 | 原生面板实机计时尚未测量 |
| Win+N 显示延迟 | 窗口事件/更新消息唤醒；显示时 33ms 后备轮询；隐藏时 250ms；模块移除 100ms 写入节流并重试失败写入 | 配套 control-center DLL 尚未加载，不能宣称完整延迟优化已生效 |
| 面板动画重复 | 已显示时的重复 Shown 不重新播放打开动画 | 配套模块尚未加载 |
| Win+Space | 保留原生 TSF/快捷键逻辑，观察输入切换窗口并锚定状态栏下方；退出时有条件恢复坐标 | 边界/负坐标测试通过，真实输入法与多屏待验收 |
| 输入面板果冻协调 | 仅修改 input root 背景为 Acrylic；其余主题配置语义不变 | XML/selector Preview 验证通过；未写入注册表 |

## 验证与产物

- 全程序编译成功；两条既存 unused-private-field 警告（glass_menu、start_panel）。
- `interaction_model_test`：Unicode/引号保存、手动覆盖、解散、损坏文件事务读取、输入面板边界、托盘保留项、图标像素一致。
- `launcher_interaction_test`：独立预览实例，不创建生产 Dock/系统钩子；显示、残留松开、收纳/改名持久化、软件页、快速重开。真实前台焦点依赖用户同时操作时会明确跳过，不把该情况计作视觉验收。
- `dock_pins_match_test`：固定与运行匹配，包括不同 Chrome profile。
- `dock_files_test`：文档识别与最近项目枚举。
- `win_key_routing_test`：2024 组合 + 100000 混合事件。
- `panel_cards_test`：面板轮廓；`ui_lifecycle_dispatch_test`：200 次所属线程任务、无同步 SendMessage 上下文。
- `dock_icon_load_test`：当前 11 个固定目标和下载目录均能读取图标；不启动应用，不重建系统图标缓存。
- `Set-ShellSurfaceTheme.ps1 -Mode Preview`：两个已有主题的选择器/Brush XML 合法。
- control-center 候选构建记录 `.local/control-center/build/latest-local@ydesk-control-center.json`，旧候选 DLL 哈希 `D9AAC92D90A1E94E26A2E77467425A1D29E2B2862AAF22BB8C0C4CE1F05061A2`；这是最终 Dock 默认引擎调整前的构建，正式部署模块前应重建。
- 源码旧文件备份 `.local/interaction-2026-11-09/before/`，审阅差异 `source-review.diff`。仓库原本全量未跟踪；本轮未提交或推送。

## 应用和回退

应用程序的可审阅入口：`scripts/Native/Apply-InteractionCandidate.ps1 -Mode Preview|Apply|Rollback`。

Apply 只替换现有用户安装目录中的 ydesk.exe 并更新 install.json，先备份、校验候选 SHA-256、正常退出并重启。保留 settings.ini、dock.tsv、Pins、桌面文件和自定义收纳数据。Rollback 校验现装程序仍为本候选后恢复备份 exe 与安装记录，保留用户新布局。

项目 AGENTS.md 规定第二目标需显式批准，且生产 Windhawk/HKLM 更新有独立阶段边界。应用程序替换已获用户批准并执行，备份/回退记录见 `.local/interaction-2026-11-09/application-deployment.json`。Windhawk 配套 DLL 和输入面板样式应单独审阅现有注册表值、做字段级备份/回退，不能用旧主题整模块 Restore 覆盖别的会话调整。

安装后顺序验收：Dock 灰块与固定/运行归属；单击 Apps 连续开关；桌面/软件页与自定义收纳重开；托盘真实应用回调；Win+A/N 鼠标与键盘、二级页面、连续切换；Win+Space 多语言/多屏。截图和用户实际反馈优先于进程存活、哈希与合成测试。
