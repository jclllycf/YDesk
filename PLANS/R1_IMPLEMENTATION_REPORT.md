# M1-R1 实现交付与人工验收记录

日期：2026-11-01（America/Los_Angeles）。  
状态：**原创 WinUI 3 源码及可运行候选已生成；编译和核心测试通过；原生窗口初始化/材质状态及正常退出有运行记录；视觉、真实鼠标与中文输入法验收未完成。R1 尚未整体通过，不进入 R2 扩展。**

## 1. 本轮实际实现

| 表面/模块 | 已写入实现 | 当前证据 |
|---|---|---|
| 浮动 Dock | 紧凑无标题栏工具窗口、全应用按钮、4个可配置演示收藏、菜单、直接退出；原创图标与140ms悬停动画 | 编译通过，运行日志有dock窗口/材质记录；未完成实际鼠标命中和视觉验收 |
| Launchpad | 12个受控应用、分类/收藏筛选、中文/英文搜索、空结果、选择反馈、Esc/×/失焦关闭逻辑 | 控件树读到搜索框、12个演示条目、分类及退出按钮；核心搜索测试通过；UI点击/IME组合输入未测 |
| 时钟 | 真实本地DateTime、分钟/日期、标题拖动、项目内坐标保存 | clock窗口创建有记录；未目视校时/拖动验收 |
| 音乐卡片 | 原创蓝色几何封面、歌曲/作者占位、明确预览标识、播放/暂停和前后预览反馈 | music窗口创建有记录；只改变本地演示状态，无音频、无播放器控制 |
| 主题与本地化 | 独立dark/light六色JSON与zh-CN/en-US字符串；菜单切换玻璃/实色、减少动画、组件显隐 | 资源随输出复制，控件树读到中文；所有UI状态及200%文字仍待人工检查 |
| 领域与存储 | 独立Core项目，DemoEntry不含启动路径/命令；收藏/组件布局、schema校验、原子保存、坏配置保留 | 14项核心测试通过 |
| Windows适配 | 只对自有HWND设置呈现、边框/DWM圆角；按工作区/DPI定位；前台最大化/全屏时收起Dock/组件 | 日志观察到收起路径；完整共存/Win+D/Alt+Tab/全屏恢复未通过人工验收 |
| 生命周期 | 本项目/当前用户session单实例，重复调用显示；退出请求关闭四个窗口和计时器 | 正常关闭日志及进程结束已确认；未做100次循环与长期泄漏测试 |

R1采用一个DesktopHost进程管理四个独立窗口；组件逻辑和Views分离，**尚未拆成独立WidgetHost进程或实现未来命名管道协议**。这是R1视觉样片的临时简化。关闭组件会关闭其窗口和时钟计时器，不留下独立组件后台。真实Catalog、应用启动、运行窗口分组、GSMTC、PowerToys适配、安装器均没有实现，不把受控演示当作这些能力。

## 2. 工具链及批准记录

开始时系统dotnet和备用dotnet9目录均未发现SDK；没有找到可用VS/MSBuild。用户在本会话明确批准仅项目内SDK后，下载微软官方.NET SDK **10.0.403 x64 ZIP**，核对SHA-512并检查解压路径后放入 `.tools/dotnet`。未运行系统安装器、未改全局PATH、未安装VS或注册Windows App Runtime。

宿主：C#、`net10.0-windows10.0.26100.0`、x64、最低OS声明22621；`Microsoft.WindowsAppSDK` 2.6.4。采用未打包、自包含输出，App SDK与.NET均随输出携带；包身份相关功能暂不使用，未注册MSIX。SDK版本固定在 `global.json`；NuGet来源仅 `api.nuget.org`；锁文件与本地缓存保留。常规构建/测试脚本将CLI home、包缓存、临时文件及日志放在项目内。

16个锁定NuGet包均已核对归档SHA-512、执行官方 `dotnet nuget verify --all`，并将其输出的签名规范化contentHash与锁文件比较，通过。清单和许可声明见 [DEPENDENCIES](../DEPENDENCIES/README.md) 与 [机器清单](../DEPENDENCIES/nuget-manifest.json)。Windows App SDK二进制包实际是Microsoft许可条款，不能泛称整个包MIT；公开发行许可/NOTICE审查尚未完成。

## 3. 构建、测试与运行证据

在项目根目录实际执行：

```powershell
& './scripts/Audit-Dependencies.ps1'
& './scripts/Build.ps1' -Locked
& './scripts/Test.ps1'
& './scripts/Start-Preview.ps1'
& './scripts/Stop-Preview.ps1'
```

最后一次构建：**0警告、0错误**。最后一次核心测试：**14/14通过**。最后编译包含启动修复和Smoke模式恢复原Profile的改动；Smoke模式本身尚未运行，不将其存在算作UI测试通过。

| 证据位置（本地忽略目录） | 内容/限制 |
|---|---|
| `.artifacts/logs/build.txt` | 最后一次成功构建输出 |
| `.artifacts/logs/core-tests.txt` | 14项测试输出 |
| `.artifacts/test-results/latest.json` | 逐项结果：模拟身份、唯一ID、中英文/宽字符搜索、类别/空结果、布局顺序往返、坏/新schema保留、无效保存、无关文件保留、负坐标/DPI和小屏夹取 |
| `.artifacts/logs/dependency-verify.txt` | 官方NuGet签名验证原文 |
| `.local/r1-preview/events.jsonl` | 原型初始化、窗口材质/实际激活、最大化/全屏收起、窗口关闭与正常退出 |
| `.artifacts/ui-observation/launchpad-accessibility.txt` | 已有窗口控件观察：搜索框获焦，12个演示项，分类、主题、语言、退出及材质标签 |
| `.artifacts/ui-observation/capture-status.json` | 截图未被接受为视觉证据的原因 |

这些本地日志/缓存没有加入Git，也未上传。核心测试中“中文搜索”是纯字符串/领域测试，**不证明中文IME输入过程正常**；“文件保留”使用受控测试文件，不声称扫描或修改过用户桌面。

### 已修复的实际缺陷

1. 首次纯代码WinUI启动在窗口出现前退出（退出码 `0xC000027B`）。补入 `App.xaml`、生成的XAML元数据/资源初始化、明确自定义Main后，重新编译并成功创建窗口。没有因此另建WPF产品。
2. 首次窗口激活可能被Windows拒绝，旧逻辑又立即隐藏界面。现在首次/再次显示Launchpad后，在首个实际输入之前保留可访问窗口；用户交互后恢复失焦关闭。该修复已有控件树可读证据，但外部点击、IME及真实鼠标完整回归仍待做。
3. 初始构建的Visible成员遮蔽警告和测试可选查询参数错误已修复，最后构建0警告/0错误。

### 截图与中断边界

窗口工具返回的目标标题/控件树是本原型，但图片内容与目标窗口不一致。**没有将该图保存或当作有效原型截图，也没有据此声称UI渲染/玻璃成功。** 桌面交互随后被中断，本轮停止发送桌面输入；未点击或向其他程序输入。之后只整理已有观察、核验构建/依赖，并通过本项目退出通道关闭原型。最终确认没有YDesktop.Preview进程存留。

目前没有可交付的有效视觉截图/录像。因此样片的视觉效果需要由用户按下节入口实际打开检查；没有自动审美循环，没有人工视觉通过结论。

## 4. 材质、焦点和层级的真实结论

- 实际日志看到Launchpad在真正激活时 `DesktopAcrylicController.State=Active`，失焦后变为 `Fallback`；Dock、时钟和音乐初始非激活时为Fallback。代码令IsInputActive跟随真实窗口激活，没有靠反复Topmost/伪造前台获取透明。
- 这证明控制器路径在运行，不证明后方内容透出、模糊观感或文字对比已经合格。**常驻失焦Dock的透明目标尚未达到运行验收**；当前会清楚显示实色降级。
- 默认不全局置顶、不注册AppBar、不隐藏原任务栏、不绑定WorkerW。前台同屏最大化/全屏会收起Dock/组件；Launchpad按用户输入后的失焦逻辑收起，首次激活被拒时保留可访问入口。这些都不是原生任务栏/桌面层语义。
- 圆角采用平台DWM圆角＋内容圆角，尚未验证跨进程边缘点击。没有把透明像素或HTTRANSPARENT等同通用穿透；没有全屏透明遮罩。
- Win+D后组件可能隐藏，重跑启动脚本可请求再次显示。永久锚定、多屏全面支持、受保护全屏恢复、资源预算和长期可靠性仍未验证。

当前不因这一版常驻玻璃未验收就自行改系统透明设置或引入Windhawk。下一次实际检查应先区分截图工具问题、真实材质fallback及窗口内容呈现；如WinUI确有关键框架阻碍，按Development Gate做一次有界修复/最小WPF对照，不同时重写两套软件。

官方接口来源延续 [M1计划第13节](M1_RESCOPED_PLAN.md)：[系统Backdrop](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)、[自包含部署](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/self-contained-deploy/deploy-self-contained-apps)。本轮先Context7 library再两次docs，核对controller状态和未打包部署；后续以实际锁定2.6.4编译结果为准。

## 5. 人工视觉验收入口

完整步骤见 [R1_USER_REVIEW.md](../docs/R1_USER_REVIEW.md)。在Codex Desktop的本项目普通权限终端执行：

```powershell
& './scripts/Start-Preview.ps1'
```

正常退出：Dock ×/菜单“退出预览”、Launchpad底部退出，或：

```powershell
& './scripts/Stop-Preview.ps1'
```

二进制及所有依赖保留在 `src/YDesktop.Host/bin/Debug/net10.0-windows10.0.26100.0/win-x64/`。启动脚本提供必需的项目路径并拒绝管理员会话；直接双击exe不是此版入口。当前实例已退出，不会自动再次启动。

建议优先反馈：真实渲染是否可见、激活/失焦的玻璃、Dock点击和放大命中、中文IME、Esc/失焦关闭、原任务栏可达、退出干净。下面是当前验收状态，不预填成功：

| 验收 | 状态 |
|---|---|
| 源码/锁定依赖构建 | Passed |
| 核心目录/布局测试 | Passed，14/14 |
| 四窗口创建/Launchpad控件可访问 | 运行记录/控件树可读 |
| Acrylic Active/Fallback区分 | 观察到状态，不等于视觉通过 |
| 正常退出、无残留进程 | Passed，本轮已确认 |
| 真正玻璃观感、失焦Dock透明 | 未通过验收；当前失焦Fallback是已知限制 |
| 实际鼠标与透明边缘命中 | Not tested |
| 中文IME组合/候选/Enter/Esc | Not tested |
| UI主题/语言实际切换和布局 | 源码/资源已实现，完整人工检查未完成 |
| Alt+Tab、Win+D、全屏、WE、多屏/DPI | 未完成完整运行验收 |
| CPU/GPU/帧时间/启动延迟 | Not measured |
| 用户人工视觉批准 | Pending |

## 6. 文件、Git与边界

新建第一方文件：`src/YDesktop.Core/`、`src/YDesktop.Host/`、`tests/YDesktop.Core.Tests/`、`ui/themes/`、`ui/strings/`；项目/构建入口 `YDesktop.slnx`、`global.json`、`Directory.Build.props`、`NuGet.Config`；`scripts/`六个开发/运行入口；`DEPENDENCIES/`清单与说明；本报告和人工验收说明。`.gitignore`新增工具、包缓存和运行数据忽略；PROJECT_BRAIN、README、ROADMAP更新实际状态。

Git仍是main、无首次提交、无remote、作者身份未配置；未add/commit/push。未跟踪文件不出现在普通git diff/stat中，最终清单以git status和本轮前后哈希为据。七份M0研究、M1重规划、Design System及Development Gate保持原文件，不重写历史证据。工具/缓存/二进制/私人日志保持忽略。

本轮操作限本项目源码、工具与输出，SDK仅在取得单独批准后解压。没有设置自启动、修改Windows或第三方配置、注册软件包、注入、重启Explorer、改变桌面文件/图标、修改Windhawk/PowerToys/Wallpaper Engine/GlassBoard/浏览器设置，没有推送远端。

## 7. 下一步

先完成人工视觉与核心交互检查，修复R1具体缺陷。失焦Dock材质、截图/真实呈现差异、中文输入及边缘命中仍是当前事项，不能用扩展功能绕过。此后才讨论R2真实Catalog、公开GSMTC、窗口身份和更完整组件生命周期；R2未开始，也未因本轮自动获得第三方安装或生产部署权限。
