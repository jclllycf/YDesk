# Product Vision — Y Windows Desktop Customization
更新：2026-11-01。以 `SCOPE_DECISION_2026-11-01.md` 为当前最高优先级的产品范围决定。

## 我们在做什么
为 Windows 11 用户制作一套可自由组合、可拆装、可恢复的桌面美化与效率体验软件。以 GlassBoard 的**使用逻辑**为视觉/交互参照：可保留完整壁纸的整洁桌面、小巧毛玻璃 Dock、All Apps、桌面音乐和时钟。参考 Mac Island & Dock 的图标动效，但不复制第三方代码/素材。不替换 Windows Explorer / Shell / DWM，不追求所有程序变成 macOS。

用户不是安装很多彼此竞争的工具，而是通过**一个可控的安装入口**选择并设置多个模块，得到统一的主题与设置中心。

## 核心用户旅程
1. 打开桌面，Wallpaper Engine 或普通壁纸正常显示，Dock 小巧透明；桌面文件都在原位置，图标显隐可由用户自行选择。
2. Dock 提供收藏和运行应用、窗口切换、搜索入口以及清晰的 All Apps。
3. 点击 All Apps → 打开自研 Launchpad，搜索、分类、文件夹、打开真实程序并返回。
4. 按需启用音乐玻璃卡片、时钟等，定位自由且不遮挡全屏或最大化窗口；未启用的组件不运行。
5. 按需调用已装 PowerToys 中选定的实用功能，快捷键冲突可提示/配置。
6. 在产品管理器中选择主题、增删模块、预览变更、切换预设或完整撤销我们实际做过的更改。

## 第一版必须有的部分
**P0 Core:** 自研透明 Dock 和 All Apps/Launchpad、一致的 UI/交互骨架、可靠的应用发现和启动、桌面文件不受破坏、基础配置与恢复。
**P1 Widgets:** 音乐/时钟的可选模块，公开 GSMTC 优先；漂亮的视觉布局应在 M1 的早期原型中出现，完整可靠性在 M2。
**P1 Productivity:** PowerToys 作为可选能力层，复用已安装版本；不能把它们所有模块强塞进单一进程。
**Packaging:** 从一开始定义模块 manifest 和恢复契约，M3 构建统一一键式安装原型；普通用户无需了解 Windhawk/REA。
**Native Adapter:** Windhawk 不作为必需依赖；只有评测自绘 Dock 不能高质量保留原生交互时才进一步使用。

## 明确暂缓
Explorer/Chrome/Edge/Start/通知/Windows Settings 等**全局界面美化**冻结，不再属于当前 P0/P1/M1/M2 的交付。M0 资料保留，未来可恢复研究。

## 设计关键词
Quiet Glass · Calm Blue · Clean Desktop · Natural Motion · Reversible.
低饱和深蓝、光线和透视可信、圆角克制、动画自然、有呼吸感；不做突兀的顶部黑胶囊。布局、字体/图标资源与业务逻辑分开，英文和中文第一版即可本地化。

## 不做
不替换 Winlogon Shell、不删除/移动用户桌面内容、不强制修改任意第三方窗口、不复制参考项目代码与受限资源、不自动修改 Chrome Profile、不承诺零后台开销、不强行隐藏原任务栏造成不可恢复的桌面、不默认安装整包 PowerToys、不安装多个同时抢占任务栏的 Dock。

## 成功条件
普通用户在一个入口选择 Core/Widgets/效率模块，在支持的 Windows 环境可安装、自由启停、可卸载；有清楚的依赖/权限提示。桌面看起来统一，工作/游戏功能仍可正常使用，资源额外开销有真实基准，任何崩溃和停止运行都不能导致桌面文件丢失。
