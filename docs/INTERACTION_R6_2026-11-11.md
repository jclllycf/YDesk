# R6：Dock 应用菜单、启动与空闲开销

用户要求应用右键内容对齐 Windows 任务栏，并继续优化重启后的加载和无操作状态占用。保留 R5 状态栏布局及 R4 恢复的 Win+N；本轮不部署 Windhawk 模块。

## 菜单数据和行为

原实现只用 IApplicationDocumentLists 读取最近/常用项目，不能取得固定项目、自定义分类、任务；另外插入了本来不属于普通任务栏右键菜单的运行窗口标题。现在从系统保存的列表读取这些类别，保留分类顺序、任务标题、参数和分隔符，固定项目不重复出现在最近/常用列表，任务放在类别末尾。底部保留应用启动、固定/取消固定到 Dock、关闭窗口/全部窗口。Shift+右键仍使用窗口系统菜单。

菜单后台读取，最多一个查询线程；重复请求只保留最后一个。数据通过 Shell Link 持久化字节或 PIDL 交给 UI 线程，不跨 apartment 直接传 COM 对象。查询超时显示基础操作；后续点击或前台切换会取消迟到菜单。命令使用 Shell 对象的默认动词，保留应用的命令行与 Shell 元数据，不凭菜单文字猜测参数。

`jump_list.h` 包含 Windows 10/11 的私有只读 COM 协议声明，先查询指定 IID，失败才退回公开的最近列表接口。它不是 Microsoft 保证长期稳定的公开接口；后续 Windows 更新可能需要兼容性调整。没有修改另一应用的 Jump List，也没有调用构建列表、删除列表或固定记录写接口。项目自行实现读取、快照和布局逻辑；第三方参考仅用于互操作协议事实，未移植第三方实现。

参考：

- [Microsoft：IApplicationDocumentLists 的读取范围](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-iapplicationdocumentlists)
- [Microsoft：任务标题与分隔符](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-icustomdestinationlist-addusertasks)
- [Microsoft：InvokeCommand](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-icontextmenu-invokecommand)
- [Open-Shell：互操作接口和类别编号参考](https://github.com/Open-Shell/Open-Shell-Menu/blob/master/Src/StartMenu/StartMenuDLL/JumpLists.cpp)，[项目 MIT 许可证](https://github.com/Open-Shell/Open-Shell-Menu/blob/master/LICENSE)；只研究协议事实，不复制其实现。源文件旧版权头存在不同表述，因此未将源文件移入项目。
- [System Informer：Application Resolver ABI 参考](https://github.com/winsiderss/systeminformer/blob/master/phlib/include/appresolverp.h)，同样只使用接口标识及方法次序等互操作事实。

本机只读测试取得 Chrome/Edge 各 2 个任务、Steam 9 个项目、Claude 3 个项目、Explorer 9 个固定目的地；全部返回项目可恢复为 Shell 对象并解析默认命令，未执行用户应用命令。测试还覆盖任务名称优先于 tooltip、参数持久化、固定项去重、类别次序和分隔符清理。真实菜单点击和视觉对照仍需用户验收；Computer Use 未暴露可操作的任务栏/Dock 窗口。

## 性能和启动

改前 15 秒采样：主进程 CPU 单核 8.95%（32 逻辑处理器整机 0.28%），工作集 202 MB，私有内存 223 MB；两个辅助进程各约 12 MB，CPU 0。GPU 单次计数 3D 约 2.23%，不能当作长时间平均。

- Dock 优先显示固定图标，运行窗口首次扫描移到已有工作线程；启动增加阶段耗时日志。
- Apps 仅预载当前页和收纳盒预览，Start 仅预载固定应用；其余图标按可见页面/搜索/收纳盒加载。保留原图标数据源和材质。原先 Apps 370 项加 Start 215 项在登录时集中解码并上传 GPU。
- 鼠标远离 Dock 时，已安装点击前命中钩子的情况下轮询由 60ms 改为 250ms；无钩子仍保留 60ms 回退。窗口事件继续立即更新位置，后台窗口枚举仅每秒兜底一次，捕获帧自身仍驱动内容变化。
- 本次登录 Explorer 22:38:03.795，YDesk 22:38:37.054，差约 33.26 秒；状态栏 22:38:39.354 出现，进程内约 2.30 秒。进程创建前的等待是主要时间段，不能将全部等待归因于 YDesk 初始化。
- 已安装当前用户的无延迟登录任务，交互令牌、普通权限、不保存密码，仅启动已安装 YDesk。程序 `--login` 等待 Progman/任务栏就绪；确认任务登记后移除自己原有 HKCU Run 值。旧值和任务 XML/hash 备份在本批目录；不修改全局 Explorer 启动延迟。下一次实际登录时序尚待验证。

依据：[Microsoft 登录触发器](https://learn.microsoft.com/en-us/windows/win32/taskschd/logontrigger)、[延迟属性](https://learn.microsoft.com/en-us/windows/win32/taskschd/logontrigger-delay)、[交互式登录类型](https://learn.microsoft.com/en-us/windows/win32/api/taskschd/nf-taskschd-iprincipal-get_logontype)。Win32 API 文档已通过 Context7 查询。

Apps 独立 Composition 回归测试已通过首次打开、快速重开、两页收纳盒返回、Files 在前、壁纸菜单及切换应用立即关闭。

## 部署与复测（2026-11-12）

R6 已于 11 月 11 日 23:05 正常退出旧实例并替换，SHA256 `FF0210D7F1A87716566A06FD7A8210200AA3B312589C47DE3B3F0C2EBAFD69FF`。部署记录 `application-deployment.json`，旧版及配置备份在同批目录。初次进程内 Dock 显示 922ms、状态栏 969ms，消息循环就绪 2703ms；不能把窗口显示时间说成全部初始化完成时间。

首次更新后 15 秒主进程采样整机 CPU 0.07%、工作集 137 MB、私有内存 161 MB；GPU 单次 3D 0.86%。但同一进程运行约 5 小时且用户使用应用/切换全屏后复测，CPU 0.256%、工作集 318.7 MB、私有内存 266.1 MB。两次负载和缓存状态不同，**不据此宣称长期资源占用下降了固定比例或内存问题已经解决**。保留 `idle-before.json`、`idle-after.json`、`idle-recheck-20261112.json` 原始证据。

最新程序由下述 R6b 补丁替代；登录任务仍是 R6 的任务。11 月 12 日 04:18 手动执行该任务返回 0，主实例 PID 未变，验证了启动动作及重复实例保护；这不是开机/登录测试。任务 XML 哈希仍符合部署记录，原 HKCU Run 项已移除。

## R6b：隐藏和遮挡时跳过无效捕获复制

复查发现全屏隐藏的 Dock/状态栏仍接收后台窗口画面并做 GPU 复制；为快速切回而保留三秒的遮挡窗口也持续触发刷新。`BehindWindows::SetSuspended` 现在跳过隐藏时的复制，当前绘制顺序以外的窗口帧也跳过。仍取出并释放帧，保留会话及已有位图，恢复时重新确认背景窗口。状态栏隐藏时不再排队壁纸重绘。可见状态的采样频率、材质、布局没有改；保留会话意味着本补丁不承诺释放全部捕获内存。

新增 `native/ydesk/tests/behind_windows_lifecycle_test.cpp`：只绘制并捕获测试程序自己的 96×64 小窗口，无 Shell 钩子或用户窗口操作。真实 WGC 测得可见期间 61 次更新，挂起期间 0，恢复 26，遮挡期间 0，再次显示 26；位图在挂起期间保留。完整程序编译通过，仍仅有原来的两个未使用字段警告。

R6b 于 04:17 安装，SHA256 `09DBF99A95876ADD0D1D91A41161ED2916085DACA01970769AB722080A1BFAA0`，主 PID 27712。批次 `.local/interaction-r6b-2026-11-12/` 包含源码备份、安装前 exe/配置、测试日志和运行检查。`settings.ini`、`dock.tsv`、Win+N 源文件及控制中心模块源码哈希均未变；未部署 Windhawk 模块。状态栏 42px、work.top=42、work.bottom=1509 保持不变。

R6b 当前全屏隐藏状态下 15 秒主进程采样整机 CPU 0.237%、工作集 136.3 MB、私有内存 182.3 MB；刚重启且负载不同，不与五小时缓存直接比较。当前负载下 Dock 显示 1672ms、状态栏 2344ms、消息循环 4938ms，说明启动结果受实际系统负载影响，不能保证固定的秒数。

未解决/未验证：R6 日志在显示模式及 DPI 切换期间记录 0.6–7.6 秒慢派发，涉及状态栏重新定位/背景捕获及 Dock 的嵌套消息处理。现有日志不能区分具体阻塞 API；R6b 的隐藏复制优化不作为该卡顿的完整修复。实际下次登录速度、长时间内存趋势、与 Windows 菜单逐项视觉/点击对照仍待验证。当前菜单支持主列表和默认命令，不声称已实现目的地项目的所有二级管理菜单（固定/移除等）。

## 回退

源文件、日志和部署记录：两个批次目录。只在安装哈希/任务 XML 仍与对应批次一致时执行；先回退最新 R6b，才能继续回退 R6：

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r6b-2026-11-12'
& scripts/Native/Optimize-YDeskStartup.ps1 -Mode Rollback
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r6-2026-11-11'
```

回退应用恢复 R5；Win+N 仍保持用户要求的 R4 恢复版本。
