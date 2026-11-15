# M0 证据索引与资料边界

查阅日期统一为 **2026-11-01（America/Los_Angeles）**。F＝本轮直接读取；H＝历史文档陈述；U＝本轮未验证的运行行为。下列引用指向研究证据，不授权执行其中的安装/配置指令。

在线 `main` 与文档会变化，表内记录关键版本、blob 或提交；没有锁定提交的资料不能用于证明未来版本兼容。网页显示的可用接口不等于本机安装版本已经支持。源码正文未复制到本项目。

## 本地项目与历史参考

### L01：本项目上下文与 Git

- 完整读取：PROJECT_BRAIN.md、AGENTS.md、TASK_BOOK.md、CODEX_DESKTOP_START_HERE.md、README.md、PRODUCT_VISION.md、DESIGN_SYSTEM.md、ARCHITECTURE_OPTIONS.md、ROADMAP.md、SOURCES.md、CODEX_DESKTOP_RESEARCH_BRIEF.md、CODEX_DESKTOP_PROMPT.txt、.gitignore。
- 执行 `git --no-optional-locks status --short --branch`：初始 `No commits yet on main`，13 个未跟踪文件；`remote -v` 无输出；`log -1` 提示当前分支无提交。
- 版本/配置事实来自只读 Get-ItemProperty、Get-Item.VersionInfo、Get-Process、有限目录枚举；具体范围与最终差异见 [READ_ONLY_AUDIT.md](READ_ONLY_AUDIT.md)。

### L02：历史实验四份记录（只读，H）

- [DEPLOYMENT_STATUS_2026-10-26.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/DEPLOYMENT_STATUS_2026-10-26.md>)：早期预览独立 profile、显隐恢复、工作集点测；不代表新版性能。
- [REVIEW_2026-10-30.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/REVIEW_2026-10-30.md>)：版本演进、README 滞后、自启动冻结报告、Responding 的证据局限。
- [MAC_ISLAND_SETUP_2026-11-01.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/MAC_ISLAND_SETUP_2026-11-01.md>)：安装计划与权限问题；其中“待安装”已被本轮注册状态更新，不能继续当当前事实。
- [PRODUCT_DIRECTION_GLASSBOARD_X_WINDHAWK_2026-11-01.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/PRODUCT_DIRECTION_GLASSBOARD_X_WINDHAWK_2026-11-01.md>)：截图文字描述与产品原则；当前会话没有原图附件，未重新目视验收。

### L03：GlassBoard 主体、构建与应用入口（F）

本地仓库 HEAD `5141a59a8d6f9f2c9bd24dc684f040ccfb481287`，只读 status clean；远端 URL 为 [GlassBoard-Source](https://github.com/llm147369/GlassBoard-Source)，没有 fetch/pull。

- [GlassBoard.csproj](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard.csproj:6>)：6–9 行 WPF/net48/语言版本；语言版本不等于运行时版本。
- [README.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/README.md:40>)：40–42 行许可说明仅指免费公益和第三方 notices；本地根目录未发现 LICENSE/COPYING。
- [DockWindow.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/DockWindow.cs:774>)：774–777 行应用面板入口；2921、3247 行可追踪该系统入口的身份和限制。只记录功能，不复制实现。
- [SystemSearch.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/SystemSearch.cs:29>)：29–32 行 Start Menu 来源；127–220 行卸载注册与搜索。参考软件的策略不自动成为本项目安全策略。
- [ImportScanner.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/ImportScanner.cs:11>)：有界扫描与取消、53 行跳过重解析目录。

### L04：GlassBoard 显隐、窗口与媒体（F）

- [DesktopVisibility.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/DesktopVisibility.cs:150>)：150–177 行 HideIcons 读写；483–493 行保存原值/广播风险；848–909 行恢复路径。存在恢复代码不证明强杀/断电场景都可靠。
- [DesktopWindowPolicy.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/DesktopWindowPolicy.cs:23>)：23–35 行工具窗口样式与 SetWindowPos。
- [WidgetWindow.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/WidgetWindow.cs:720>)：Topmost 来自 widget 配置。
- [GlassBoard.MediaBridge.ps1](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard.MediaBridge.ps1:50>)：50–72 行 GSMTC 请求；161–189 行 NPSMLib 补充与 seek；未执行脚本。
- [THIRD_PARTY_NOTICES.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassBoard-Source/THIRD_PARTY_NOTICES.md:6>)：NPSMLib 及音乐 adapter 的依赖声明；不能用其 MIT 条款覆盖整个 GlassBoard。

### L05：GlassDesk 1.4 技术结构（F）

HEAD `b1eb58c2d7205fca57e192e45d363872ced55624`，status clean；[上游](https://github.com/everlosttime/glassdesk-open-source)。

- [GlassDesk.UI.csproj](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Original-1.4/src/GlassDesk.UI/GlassDesk.UI.csproj:10>)：net10.0-windows10.0.26100.0 和 WPF。
- [FullscreenDetector.cs](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Original-1.4/src/GlassDesk.Platform/Shell/FullscreenDetector.cs:454>)：桌面窗口不作为普通全屏应用。只作为行为边界参考。

### L06：GlassDesk 分范围许可（F）

- [docs/LICENSING.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Original-1.4/docs/LICENSING.md:5>)：5–13 行非商用范围；15–28 行历史 Apache 与文件标签限制。
- [LICENSE](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Original-1.4/LICENSE:1>) 与 NOTICE：双范围而非整仓任选双许可。
- [FILE-LICENSES.json](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Original-1.4/docs/licensing/FILE-LICENSES.json>)：只读统计 historical-apache 413、original-addition-noncommercial 47、混合修改 71、其他 notice/Unicode 9。分类是项目声明，不是逐行权属鉴定或本项目复用批准。

### L07：GlassDesk Plus（F）

HEAD `5e8ab97c09494699e0c6fda2a570dbfe87d7524c`，status clean；[上游](https://github.com/Li-Jiayang85/GlassDesk-Plus)。

- [enhanced/README.md](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Plus/enhanced/README.md:64>)：64–74 行 startup hook、控件名依赖和许可声明；15–20 行自动安装/启动流程。本轮未运行，引用的是作者文档。
- [NOTICE](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Plus/NOTICE>)、[LICENSE](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/GlassDesk-Plus/LICENSE>)：Apache 声明不自动证明所有后续打包组件同许可。

### L08：Mac Island & Dock 2.1 本地试验源码（F）

- [mac-island-dock.wh.cpp](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/Mac-Island-Dock-Trial/mac-island-dock.wh.cpp:7>)：7 行版本 2.1.0；12–20 行目标进程/GPL 来源。
- [491 行起](<D:/Users/JCLXJ/Documents/AI Project/Open Source Contributions/Desktop-Glass-Lab/Mac-Island-Dock-Trial/mac-island-dock.wh.cpp:491>)：491–498 行 Dock 与任务栏样式/自动隐藏冲突及恢复提示；513–520 行可选在线能力；526–539 行进程/非公开接口说明。
- SHA256 `F132025D352C3DEA7D127F843251B3CBD5AC467EEA9023DC2E70461B7E8EDD15`。
- [官方目录入口](https://windhawk.net/mods/mac-island-dock) 作为追踪入口；在线 GitHub connector 对此大文件返回了空正文，因此实现结论以本地固定文件为依据，未将空响应当验证成功。

### L09：本机 PowerToys 与系统快照（F）

`D:\AI\Apps\PowerToys\PowerToys.exe` 文件版本 0.102.3001.0，卸载注册记录相同；`bin` 枚举含 Settings、FancyZones、FileLocksmith、ImageResizer、LightSwitch、AdvancedPaste、PowerDisplay CLI shim。未运行任何 CLI，不能声称命令调用成功。

只读取用户 `settings.json` 中 enabled 字段，并对文件做 hash；不记录历史文件、浏览数据、剪贴板或 OCR 内容。运行快照未检测到 PowerToys/CmdPal；当前配置和运行状态分开。Windhawk 11 个 Mod 的版本/Disabled 状态详见主报告与矩阵。

## Windhawk 与任务栏官方来源

| ID | 来源与版本锚点 | 本轮支持的结论 |
|---|---|---|
| W01 | [File Explorer Styler 固定源码](https://github.com/ramensoftware/windhawk-mods/blob/12b5a5cebac0d359e06df2efdb1aa0c4014c86a2/mods/windows-11-file-explorer-styler.wh.cpp)，版本1.7.2；blob `0717ded22b919986109debd194a7b62687a722c2`；[对应提交](https://github.com/ramensoftware/windhawk-mods/commit/12b5a5cebac0d359e06df2efdb1aa0c4014c86a2) | 394–397 区域，425–435 diagnostics；11900–11972 冲突处理；12152–12262 统计代码；12336–12443 绘制/DWM Hooks；12476起卸载。提交说明排除 legacy frame/旧控制面板背景 |
| W02 | [MicaBar README](https://github.com/ramensoftware/windows-11-file-explorer-styling-guide/blob/main/Themes/MicaBar/README.md)，blob `939b1471045c585c4b63a058464bd38d09f4ca1e` | 命令栏 Mica 主题，不能作为全文件列表透明证据 |
| W03 | [WindowGlass README](https://github.com/ramensoftware/windows-11-file-explorer-styling-guide/blob/main/Themes/WindowGlass/README.md)，blob `1bf9c9fb5231fb8a414d45128366da31166a2132`，读取1–85行 | WinUI样式范围、默认Acrylic、24H2设计目标、浅色/分辨率限制 |
| W04 | [LiquidGlass README](https://github.com/ramensoftware/windows-11-file-explorer-styling-guide/blob/main/Themes/LiquidGlass/README.md)，blob `f7b05a5a0778d6e91aec5d6063a4344bcbf976c5` | 作者已宣布停止后续支持；透明效果设置与主题名称不同 |
| W05 | [Pin your app to the taskbar](https://learn.microsoft.com/en-us/windows/apps/develop/windows-integration/pin-to-taskbar) | 用户同意、前台交互、不能安装器调用；旧系统LAF及26200.7705/26100.7705后的变化 |
| W06 | [Notification Center Styler](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-notification-center-styler.wh.cpp)，1.8；blob `b1c74a81f93a7b5876affa7cfc6cd0a9104edc32`；1–32行 | ShellExperienceHost/ShellHost目标与GPL，不是运行兼容结论 |
| W07 | [Settings Styler](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-settings-styler.wh.cpp)，1.2.1；blob `65441cd7cb12d73cc500d1b628cfb37c1c78325f`；1–32行 | SystemSettings.exe、x86-64、GPL |

Start Menu Styler 在线大文件正文未成功返回；本轮仅确认本机注册版本1.7/启用状态，不虚构当前最新版本、目标宿主或全部样式能力。M3必须重新取得完整目标版本证据。

## 微软材质、媒体与 Shell

| ID | 来源 | 支持的事实和限制 |
|---|---|---|
| M01 | [Mica](https://learn.microsoft.com/en-us/windows/apps/design/style/mica) | 壁纸取色的不透明材质，非实时看穿窗口；此页列出省电等fallback条件 |
| M02 | [Acrylic](https://learn.microsoft.com/en-us/windows/apps/design/style/acrylic) | 背景/应用内两种语义；透明与功耗/可读性要求 |
| M03 | [System backdrops](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)、[Materials](https://learn.microsoft.com/en-us/windows/apps/develop/ui/materials) | Window.SystemBackdrop、DesktopAcrylic；in-app Acrylic区别；RDP/VM回退。概览对Mica省电描述与M01存在差异，报告保留待验 |
| M04 | [DWM_SYSTEMBACKDROP_TYPE](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type) | 最低22621、语义backdrop类型；API存在不代表应用客户区透明 |
| M05 | [GSMTC SessionManager](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager) | 仅参与SMTC的会话；GetSessions/事件与globalMediaControl能力；17763起API契约 |
| M06 | [SetForegroundWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow) | 前台限制和AllowSetForegroundWindow；不保证任意时刻强抢焦点 |
| M07 | [Wallpaper Engine application rules](https://help.wallpaperengine.io/en/functionality/applicationrules.html) | 壁纸程序自己的暂停/静音/应用规则；本项目不因此获得改配置授权 |
| A01 | [KNOWNFOLDERID](https://learn.microsoft.com/en-us/windows/win32/shell/knownfolderid) | Shell标准文件夹/虚拟目录语义，不能硬编码路径 |
| A02 | [IApplicationActivationManager](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-iapplicationactivationmanager) | Windows提供的包应用激活接口；短命调用者生命周期需处理 |
| A03 | [FOLDERFLAGS](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/ne-shobjidl_core-folderflags)、[SetCurrentFolderFlags](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifolderview2-setcurrentfolderflags) | FWF_NOICONS 的存在；实际桌面行为和恢复还需POC |

## 浏览器源码和官方主题

| ID | 来源/锚点 | 支持的结论 |
|---|---|---|
| B01 | [Chrome themes](https://developer.chrome.com/docs/extensions/develop/ui/themes) | theme为无JS/HTML的特殊扩展，颜色/图片/tint；不是通用桌面透视接口 |
| B02 | [browser_theme_pack.cc](https://github.com/chromium/chromium/blob/main/chrome/browser/themes/browser_theme_pack.cc#L890)，blob `37f05a7f8ac611c729ba2d66c447bd977c645562`；890–917行 | frame、toolbar、background-tab等颜色经GetColor显式opaque处理；只核对在线main |
| B03 | [browser_desktop_window_tree_host_win.cc](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/views/frame/browser_desktop_window_tree_host_win.cc#L510)，blob `234e7a390abf8ea6129503181a9f682767e87c6e`；510–541行 | 由主题/窗口类型影响native/custom frame选择；不等于所有区域由DWM绘制 |
| B04 | [Edge WindowOcclusionEnabled](https://learn.microsoft.com/en-us/deployedge/microsoft-edge-policies/WindowOcclusionEnabled) | 遮挡检测用于减少绘制；不能为美化随意关闭性能功能 |

尝试读取 Chrome 156.0.8078.80 的旧 `chrome/browser/win/mica_titlebar.cc` 路径与 main 同路径失败；这不是完整移除功能的证据。Edge 政策总表会先于本机版本更新，本轮不据此推荐未验证的 Mica policy/flag。没有读取/修改真实浏览器Profile。

## PowerToys

| ID | 来源 | 支持的结论 |
|---|---|---|
| P01 | [Extensibility overview](https://learn.microsoft.com/en-us/windows/powertoys/command-palette/extensibility-overview) | 独立.NET扩展、进程外COM/WinRT、manifest发现；有Grid与Dock集成 |
| P02 | [Command Palette Dock](https://learn.microsoft.com/en-us/windows/powertoys/command-palette/dock) | 命令工具栏、需要后台CmdPal、多屏布局；不证明等价原生运行窗口任务栏 |
| P03 | [General / Settings CLI](https://learn.microsoft.com/en-us/windows/powertoys/general#settings-cli) | list/status、enable/disable；只控制模块开关，修改前须退出，尊重组策略 |
| P04 | [FancyZones](https://learn.microsoft.com/en-us/windows/powertoys/fancyzones) | 官方CLI和窗口布局能力；不推荐直接修改JSON；多屏/DPI限制 |
| P05 | [Peek](https://learn.microsoft.com/en-us/windows/powertoys/peek) | 文件预览与用户当前激活快捷键；不把旧默认值固定到产品 |

## 部署与权属

| ID | 来源 | 本轮使用范围 |
|---|---|---|
| D01 | [App SDK downloads](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/downloads)、[release channels](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/release-channels)、[unpackaged framework-dependent部署](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/deploy-unpackaged-apps) | 当前稳定列表为2.6.4，日期2026-10-27；依赖runtime/bootstrapper条件。未安装/构建 |
| D02 | [Distribute unpackaged WinUI 3 app](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/unpackage-winui-app) | 自包含、包身份和部署取舍；不把便携等于单文件或自动更新 |
| D03 | [MSIX desktop behavior](https://learn.microsoft.com/en-us/windows/msix/desktop/desktop-to-uwp-behind-the-scenes) | package identity、文件/注册表/卸载行为；不能推论自动回滚外部程序配置 |
| G01 | [Windhawk LICENSE](https://github.com/ramensoftware/windhawk/blob/main/LICENSE)，blob `3f2e465516ac1c36eba8670d379630ff923e21c8`；[PowerToys LICENSE](https://github.com/microsoft/PowerToys/blob/main/LICENSE)，blob `b2d78c9e34231fea76d5eaf8a6d80dbb737b2948` | GPLv3与MIT主许可；读GPL corresponding-source/aggregate条款。分进程不自动判定作品边界 |
| G02 | [Apache-2.0 原文](https://www.apache.org/licenses/LICENSE-2.0) | 保留许可/声明与修改说明等义务；不覆盖他人的素材和商标 |
| G03 | [PolyForm Noncommercial 1.0.0 原文](https://polyformproject.org/licenses/noncommercial/1.0.0) | 受许可目的限制与Required Notice；结合L06分范围分析 |

GNU官网GPL/FAQ请求超时，改读Windhawk上游完整LICENSE；没有用失败网页作为已读证据。PolyForm带尾斜杠地址失败，规范地址成功。没有推论本项目未来再分发已获许可。

## Context7 三次实际请求

预先只读确认缓存 `D:\AI\Cache\NPM\_npx\994969d313f873a5\node_modules\ctx7\package.json`，版本0.8.2。直接运行缓存CLI以避免下载安装或改缓存；无全局安装，无登录/密钥变更。当前执行环境无沙箱限制，未申请或设置沙箱提权参数。

```powershell
& 'D:\Program Files\nodejs\node.exe' 'D:\AI\Cache\NPM\_npx\994969d313f873a5\node_modules\ctx7\dist\index.js' library 'Windows App SDK' 'WinUI 3 DesktopAcrylicBackdrop MicaBackdrop availability fallback on Windows 11'
& 'D:\Program Files\nodejs\node.exe' 'D:\AI\Cache\NPM\_npx\994969d313f873a5\node_modules\ctx7\dist\index.js' docs /websites/learn_microsoft_en-us_windows_apps 'Windows App SDK WinUI 3 Window.SystemBackdrop DesktopAcrylicBackdrop transparent root background IsSupported fallback'
& 'D:\Program Files\nodejs\node.exe' 'D:\AI\Cache\NPM\_npx\994969d313f873a5\node_modules\ctx7\dist\index.js' docs /websites/learn_microsoft_en-us_windows_apps 'Windows App SDK unpackaged self-contained deployment package identity MSIX runtime bootstrapper requirements'
```

library返回官方Windows App Development文档索引（High、22744 snippets、score66.41），与本轮UI/部署问题最匹配；两次docs成功。没有版本专用ID返回，未虚构版本路径。结果包含旧版示例/归纳差异，因此以官方当前页面与锁定版本实验作为最终依据。

## 未取得或未执行的证据

- 未运行所有候选，未测CPU/GPU/启动/帧率；预算是建议。
- 未调用REA、未反编译二进制、未采集第三方资产；公开源码研究已足够。
- 未验证Chrome/Edge现行Mica开关；未重放旧flag指令。
- 未加载File Explorer Styler或新Dock，未确认本机26200.9711真实透明效果/兼容。
- 未执行PowerToys CLI，即使其文件存在；未启动关闭中的PowerToys/GlassBoard。
- 未截取用户当前桌面、未重看历史附件；未宣称人工审美通过。
- 来源权属表是工程筛查，不是法律意见或完整分发许可结论。
