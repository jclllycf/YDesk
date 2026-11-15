# YDesk 液态玻璃专项研究：深色与浅色下一轮改进

研究开始：2026-11-05；交付：2026-11-06（America/Los_Angeles，文件名保留起始日期）。研究对象为本轮实际源码、已安装 YDesk 的文件身份、用户反馈和原 iPhone 参考视频。Claude 继续负责产品开发。

**结论：保留现有 C++ / Direct2D / Windows Composition 渲染基础，先修正重复边缘、截白和散射叠加，再改善折射曲线、厚度与动态光照。浅色优先解决白框与泛雾；深色保留已有层次，改善边缘的柔和度和光影一致性。** 单纯再调高折射、彩边或阴影，容易加剧当前问题。

执行任务、参数起点和验收见 [Claude 改进方案](CLAUDE_GLASS_IMPROVEMENT_PLAN_2026-11-05.md)。本报告不是实施或部署记录；没有修改产品源码、运行中的 YDesk、Windows 或第三方配置。

## 1. 本轮真实基线与证据等级

F＝直接读取的代码/API/文件事实；N＝离线数值或隔离 API 实验；V＝本轮目视参考视频；I＝由上述证据推断、尚需产品 A/B；P＝建议。

| 项目 | 本轮结果 |
|---|---|
| 活跃代码 | native/ydesk/src；早期 src/YDesktop.Host 的 WinUI 原型不是本次优化对象 |
| Windows | 只读注册表：25H2，26200.9711 |
| 运行进程 | 读取时 YDesk PID 20212；未停止或重新启动 |
| 安装文件 | C:/Users/JCLXJ/AppData/Local/Programs/YDesk/ydesk.exe |
| 安装文件 SHA256 | 78F26E59A4C5089429F0CB77E8CE691211175EE9C2429AC6C97444F3CBCB9ADD；与当前交接记录一致 |
| 当前玻璃设置 | 只读 settings.ini 的 glass 段：mode=0（自动）；未写入 |
| Git | main，无 HEAD 提交，无 remote，项目文件未跟踪；空 git diff 不能证明没有文件变化 |
| 视觉证据 | 用户本轮描述＋重新抽取原 iPhone 视频；未切换生产界面、未获取本轮新版 Start / Win+X 深浅色成对截图 |
| 工程验证 | 无窗口 WARP/Direct2D 属性探针，以及现有光学公式的数值分析；没有运行产品测试、重新构建产品或测得产品性能 |

源码指纹：liquid_glass.h = BF56AE97F498FDE17AD41E44A1124D85F83165173D9718B51E5F4B403F92619E；adaptive_material.h = D9FFE584526D52ACFE0D84E7F409D185D38FFBDB0B2E46C68552BCB82C4065D2；launchpad_material.h = 015ECB30B88159BCA60D87C81D36DE37A806BED818FD0B36976B72C9676BB3B6。行号均指该快照。文件身份吻合不等于已证明源码与二进制可复现构建。

已查阅当前范围决定、任务书、愿景、架构、路线图、设计系统、M1 计划、Claude 交接和 M0 历史证据。现有工程已经出现自有 Start/Win+X 界面；本轮只研究这些已存在界面的材质，不恢复旧 WinUI 路线，也不扩大系统界面改造范围。历史 M0 和 PLANS 文件保持原样。

## 2. Apple 的机制，以及应如何参考

### 2.1 官方可确认的部分

Apple 将透镜折射、几何相关高光、环境自适应与交互动效作为一个系统；尺寸变大时，折射、散射和阴影会协同变化。光源可随交互移动。大菜单不会为了追随背景而频繁整面翻转深浅。它不是固定的白边加模糊。[A1：Meet Liquid Glass，Dynamics / Adaptivity / Principles](https://developer.apple.com/videos/play/wwdc2025/219/)

Regular 与 Clear 是使用场景不同的材质变体，不等于深色和浅色主题。Regular 服务文字可读性，Clear 优先保留媒体背景。HIG 的 35% 暗化是亮媒体上的 Clear 可读性建议，不是所有玻璃的强制配方，也不是折射率或通透度的定义。[A2：Materials](https://developer.apple.com/design/human-interface-guidelines/materials)

| 平台 | 开发者公开接入方式 | 对 YDesk 有用的启示 |
|---|---|---|
| iPhone / UIKit | UIGlassEffect 放入 UIVisualEffectView；支持交互、尺寸适应、深浅外观和容器组合 | 状态、尺寸与材质共同变化；文字使用语义颜色，而非假定所有背景都适合固定白字 |
| Mac / AppKit | NSGlassEffectView；NSGlassEffectContainerView 统一邻近玻璃的采样与外观 | 采样范围超出形状；同组表面共享背景，避免互相采到已渲染玻璃；桌面焦点状态也是外观输入 |

来源：[A3：UIKit，20:28–24:33](https://developer.apple.com/videos/play/wwdc2025/284/)，[A4：AppKit，17:30 起](https://developer.apple.com/videos/play/wwdc2025/310/)。以上是平台 API 与行为事实；本轮查阅的公开资料没有提供 Apple 的完整内部 shader、精确折射率或全部材质参数。

Windows 不能直接调用这些 Apple 材质 API。可独立实现相似的视觉机制，不能声称移植或精确复刻 Apple 渲染器。也不应把 Mac 大型侧栏、iPhone 通知卡片和小按钮机械套成一份数值配置。

### 2.2 对原 iPhone 视频的复核（V）

原文件：C:/Users/JCLXJ/AppData/Local/Temp/JKME9022.MP4。ffprobe：1126×2436，16.313333 秒，877 帧；标称帧率 60000/1001，平均 87700/1633，不能直接用“帧号÷60”确定时间。本轮按时间 0/3/6/9/12/15 秒抽样，并查看 6 秒完整帧，不声称逐帧看完 877 帧。没有设备型号、iOS 小版本、显示亮度及辅助功能设置证据。

![iPhone 原视频关键帧：从左到右约 0、3、6、9、12、15 秒](assets/liquid-glass-2026-11-05/iphone-reference-contact.png)

观察：

- 6 秒处，卡片靠近红色图标的位置出现红色边缘；背景颜色参与边缘外观，不能用固定白光代替。
- 同一帧中，通知卡片正文下有明显柔化，较大透明区域仍保留壁纸轮廓；小圆形按钮又是另一种强度。视频不支持“Apple 所有表面都完全无模糊”。
- 深色壁纸上的轮廓较克制；有底色、细边与亮暗变化共同表达厚度，不是整周等亮的发光轮廓。
- 随着面板经过图标，边缘携带的颜色改变。可见现象不能单独证明 Apple 使用了某个 RGB 分离公式；折射拉伸、背景色、色散及视频压缩均可能影响彩边。

完整局部观察入口：[6 秒原尺寸帧](assets/liquid-glass-2026-11-05/iphone-frame-06s.png)。这些是用户提供视频的研究副本，仅用于项目内部对照，不作为可分发产品资产。

### 2.3 独立实现参考的价值与边界

kube.io 作者的光学实验把边缘截面、导数、折射与位移图关联起来，适合校准“为什么有厚度”。文章明确采用简化条件，演示也不是生产组件；不能把它的 CSS/SVG 参数直接当 Apple 的材质规范，更不能因此改用网页宿主。[R1：作者原始技术说明](https://kube.io/blog/liquid-glass-css-svg/)

本轮未复制该文章代码、Figma shader、GlassBoard / GlassDesk / Mac Island 源码或素材。项目独立实现继续使用公共 API 与原创规格。

## 3. 当前白边和雾感的具体来源

### F1：额外 FolderRim 没有随玻璃引擎的优化一起退场

launchpad_material.h:142–166 的 FolderRim 顶部 alpha = 0xD9/255 ≈ 85.1%，中间 18.0%，底部 34.9%。

- start_panel.h:71–78：先插入 LiquidGlass，再无条件叠加 FolderRim。
- desktop_stack.h:48–57：同样叠加。
- glass_menu.h:86–98：Material::Folder 才叠加；默认 Dock/Win+X 没有这层。

**确定事实：不同表面的边缘层数不一致。推断：这很可能是 Start 比 Win+X 更像白框的重要原因，必须做关闭该层的单变量对照。** 只调 LiquidStyle 的 specular 或 lightClear 无法移除外层白边。

### F2：“背景取色细边”仍在将中亮度颜色截成白色

liquid_glass.h:154–160：每个通道执行 clamp(1.45×C + 0.10)。C ≥ 0.62069 就变成 1。灰白背景的三个通道会一起饱和，彩色高亮也会失去层次。随后在 :731–733 以 clear 情况下 0.85 的不透明度画 1.1 DIP 描边。

这是一条高亮颜色复制描边，不是对光能汇聚的求解。变量名 caustic/rimTint 不足以证明实现了物理焦散或保色反射。[M1：Color matrix，ClampOutput 与 alpha 模式](https://learn.microsoft.com/en-us/windows/win32/direct2d/color-matrix)

### F3：白色高光仍是多套独立层叠加

liquid_glass.h:698–755 仍包含法线光图、全周渐变白边、两个角部 glint、dimmed 内侧白线，以及前述取色细边。clear 的白边并未关闭：顶部原始 0.95×0.45 = 0.4275。

在“灰白颜色已截白、描边像素完全重合且完全覆盖”的简化条件下，白边与取色边合成 alpha 约 91.4%；再叠 FolderRim 可达约 98.7%。**这只是 source-over 数学示例，不是实际屏幕测得的不透明度**；实际还受描边位置、抗锯齿和背景影响。它说明各层单独看似克制，叠加后仍能近乎实白。

### F4：clear 分支的边缘散射比 dimmed 更重

liquid_glass.h:169–182：clearScatter=3、caustic=1.3。PanelStyle 的 blur=0.3、scatter=0.7，所以边缘模糊标准差 clear=2.4 DIP、dimmed=1.0 DIP；Dock clear=2.0 DIP。散射权重覆盖整段 bezel，按 (1−t)^3 衰减（:541–551），并非只在一条物理像素细边里发生。

用户觉得浅色更雾，与这条代码路径存在直接机制关联。把低全局 blur 当成“已无雾”的证据不成立。需要分开关闭散射、白光图和色调压缩，才能量化各自贡献。

### F5：中心颜色也在被压缩，深浅与光学参数耦合

adaptive_material.h:167–196 以背景亮度或手动 Light/Dark 决定 look.depth；它不是几何厚度。LiquidStyle.depth 则是几何位移幅度，两者同名但含义不同。

UpdateTone（liquid_glass.h:359–364）执行 C'=(hi−lo)C+lo。暗部 lo 可抬到 0.07–0.08，白端 hi 可压至 0.82–0.88；整体对比随之降低。与此同时 look.depth 还切换白边、散射、色散与内阴影。调一项观感，会连动许多不相关项。

Dock 主体 m_depth 默认 0 且未接入同样的切换路径；标签另有 SolveGlass。因此当前菜单里的 Light/Dark 不是全产品的完整主题状态。报告采用“清透分支 clear / 压暗分支 dimmed”描述旧实现，避免把它们误认作 Apple Clear/Regular 或 Windows 深浅主题。

### F6：文字局部磨砂可能连成雾带

TextFrost 的 kPad=9 DIP（text_frost.h:137），常规 blur 基值 5，叠加 busy 后可到 9–10 DIP；dimmed 才再减 40%。文字附近的 blur patch 能显著影响大片背景，密集行可能重叠。它的 BackdropBrush 读取已经画出的玻璃，还可能包含先前的局部层；是否产生递归柔化取决于具体层序，**尚待隔离图层验证**。

“只在文字下磨砂”的设计方向可以保留，但需要真实 ink mask、局部强度和合并后的覆盖面积约束，不能只检查类名或全局 blur 参数。

## 4. 为什么加大折射不一定更晶莹（N）

当前 EdgeBend 使用折射率 1.5、立方截面及 257 个 LUT 点（liquid_glass.h:415–434）。最大弯折在距边缘约 4.69% bezel 的位置，峰值很靠外侧。Direct2D 根据位移图重采样背景，采样到子像素时会插值。[M2：Displacement map](https://learn.microsoft.com/en-us/windows/win32/direct2d/displacement-map)

对直边，令 d 为向内距离、b 为 bezel、D 为 depth、f 为归一化 LUT，取样坐标 q(d)=d+D·f(d/b)。导数 dq/dd=1+(D/b)·f'。当前 LUT 最小 f'≈−2.22289：

| 配置 | 绿色通道最小导数 | 蓝色通道最小导数 | 峰值 R–B 间距 |
|---|---:|---:|---:|
| Dock clear，12/28，色散 .077 | 0.0473 | −0.0260 | 1.848 DIP |
| Panel clear，16/36，色散 .099 | 0.0120 | −0.0858 | 3.168 DIP |
| Panel dimmed，16/36，色散 .045 | 0.0120 | −0.0324 | 1.440 DIP |

接近零意味着很长一段输出采样到几乎相同的背景位置，容易形成强拉伸条带；负值意味着局部采样顺序反转。故代码注释“depth 小于 bezel/2 就永不折返”并不充分，必须看曲线导数及 RGB 全部通道。

**这是未量化 LUT 的直边模型，不是 GPU 成品缺陷的实测。** 圆角的二维雅可比、8-bit 位移图量化、DPI、插值还会改变结果。真实玻璃可存在焦散和复杂映射；针对这个 UI 的清晰度目标，建议先建立保守、无折返的基线，再评估是否需要受控的更强透镜。

复现：[optics-analysis.js](assets/liquid-glass-2026-11-05/optics-analysis.js)；[输出 JSON](assets/liquid-glass-2026-11-05/optics-analysis-output.json)。候选 D=8/b=28 与 D=11/b=36、色散 .02 在该模型下仍保留约 .35/.31 的最小蓝通道导数；这只是实验起点，不是审美定稿。

## 5. 可读性与色彩需要单独解决

### 5.1 保留白字偏好，但不能用整面泛雾来支付可读性成本

历史用户偏好包括白字；下一轮默认保留。白字覆盖纯白背景，如果不改变局部背景、不增加有效轮廓，也不允许换字色，无法同时获得可靠对比。应先选择小范围的局部对比底、窄字形阴影与必要柔化，避免整张面板升灰、加黑或铺白。

另提供独立的“浅色玻璃＋深色语义文字”对照供用户选择，不静默替换已有偏好。Apple 语义文字机制可以借鉴，不能把它当成已获用户批准的文字颜色变更。

scripts/Native/Test-GlassContrast.ps1 用整面 P80 估计白字对比。它能做背景趋势诊断，不能证明每段文字都可读，也无法验证 halo 的实际局部贡献。后续要测固定文本位置、真实前景色和局部背景，另外人工检查细字、中文与运动场景。4.5:1 普通文字 / 3:1 大文字作为项目目标；截图抗锯齿边缘不能机械等同规范颜色计算。[M3：W3C Contrast Minimum](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html)

### 5.2 不应把尚未证明的 API 猜测写成根因

微软 Saturation 文档给出范围 0–1、默认 .5；当前产品使用 1.08/1.15/1.22 且忽略 SetValue 返回值。[M4：Saturation](https://learn.microsoft.com/en-us/windows/win32/direct2d/saturation)

本轮专门建立无窗口、无捕获、无注册表写入的 WARP/Direct2D 探针。26200.9711 上，1.06/1.08/1.15/1.22 均返回 S_OK，GetValue 返回请求值。**因此不能声称当前因参数越界而必然退回 .5，不能把这项当已证实的去饱和根因。** 探针未覆盖 Composition 工厂和硬件最终像素输出。仍建议记录 HRESULT、明确饱和度数学语义，并用受控色卡检查输出。

[探针源码](assets/liquid-glass-2026-11-05/saturation-probe.cpp)；[实际输出](assets/liquid-glass-2026-11-05/saturation-probe-output.txt)。使用已安装编译器只编译该研究探针，没有构建或部署 YDesk。

### 5.3 HDR 是独立待测分支

wallpaper_source.h:60–70、behind_windows.h:160–161/225/235、gpu.h:59–62 使用 BGRA8。微软指出 HDR 捕获可能在此路径出现裁切/褪色，并建议整个捕获链使用浮点格式。**本轮未确认显示器 HDR 状态，不能把用户当前雾感归咎于 HDR。** 若 SDR 去雾后仍存在亮部失真，再验证端到端 FP16、颜色空间与输出 tone mapping；单改一张纹理格式不够。[M5：Screen capture / HDR](https://learn.microsoft.com/en-us/windows/uwp/audio-video-camera/screen-capture)

## 6. 推荐的改进方向

| 目标 | 浅色／清透方向 | 深色／压暗方向 |
|---|---|---|
| 轮廓 | 去重复白框；仅保留随法线和环境变化的细高光、必要局部暗反射 | 保留轮廓层次，削减双边线与大面积内侧黑带 |
| 透射 | 中央接近原背景；取消无条件抬黑及边缘固定截白 | 保留背景色与局部对比；只为实际可读性需求压暗 |
| 厚度 | 稳定的折射梯度＋柔和外阴影；亮背景需要少量暗线索 | 边缘亮暗配对，避免整圈发光或塑料黑框 |
| 散射 | 狭窄边缘、低增益；文字柔化单独控制 | 按内容复杂度小幅调整，不跟 dim 因子机械联动 |
| 彩边 | 先关闭校准；随后按物理像素限制弱色散 | 同样限制，不能用较暗背景掩盖过强 RGB 错位 |
| 动态 | 光源响应短时 hover/open，背景颜色随实际采样变化 | 同一光照模型，强度与对比策略不同；静止时安静 |

建议一次定义五个独立维度：MaterialRole（表面用途）、Appearance（外观偏好）、BackdropStats（背景统计）、OpticalGeometry（厚度/曲率）、LegibilityPolicy（文字与局部对比）。depth/dim 的同名混用先拆开。此为 YDesk 的原创工程分层，不声称是 Apple 内部架构。

优先沿用现有 Direct2D 位移/颜色/合成图，外加可开关的分层诊断。只有这一轮证明 API 图成为性能或连续法线的瓶颈，才单独评估自定义 shader；不要先重写整个渲染栈。

## 7. Windows 的实际范围、成本与回退

| 表面/路线 | 本轮建议及技术范围 | 成本与边界 |
|---|---|---|
| 自有 Dock、Start、Win+X、收纳面板、标签 | 在 native/ydesk 的玻璃管线内统一材质；复用内存中的背景来源 | 中等，重点是叠层、参数和局部重绘；不要求新增 Windhawk 注入 |
| 系统通知、托盘弹窗、Windows 原生菜单 | 此轮不扩展；未来只在既有适配能力内统一颜色、圆角、阴影等 | 当前样式配置不能直接获得 YDesk 的位移采样管线；新注入是另一阶段 |
| Explorer UI | 自有玻璃覆盖其背景，不等于改造 Explorer 客户区 | 不纳入此次材质任务 |
| Chrome 窗口框架、网页内容 | 两个绘制层；网页 SVG 演示只能证明页面内滤镜 | 不修改浏览器主题/Profile，不宣称使第三方整窗透明 |
| Mica / Acrylic | Mica 是壁纸取色的不透明材质；Desktop Acrylic 可呈现后方的毛玻璃；in-app Acrylic 是应用内混合 | 都不是现有晶莹折射效果的替代证明；适合作为明确的降级/普通面板方案 |

微软依据：[M6：Mica](https://learn.microsoft.com/en-us/windows/apps/design/style/mica)、[M7：Acrylic](https://learn.microsoft.com/en-us/windows/apps/design/style/acrylic)。

首验目标为本机 Windows 11 x64 26200.9711；26100 系列需按实际 UBR/GPU 单独验证，不承诺 Windows 10、ARM64 或其他 build。现有 LauncherGlassAllowed 已检查 RDP、省电、关闭透明和高对比度，但“检查存在”不等于所有调用方正确退化。正式候选应在这些条件下切到可读实色，并停掉无用捕获/色散，退出远程会话后验证恢复。

现有 BehindWindows 会逐窗口捕获并在本进程内合成，且排除本进程窗口。它不是 DWM 最终背景的完美等价物：最多六个窗口、透明叠层、受保护或失败捕获都有误差。失败分支目前可绘制浅色面（behind_windows.h:102–107）；应明确识别 fallback，避免将失败占位色误调成材质配方。后续自适应优先从与渲染一致的干净场景取得统计，避免再采到自己的成品。

## 8. 工作量、验证与交付裁决

建议分成“基线＋去白框去雾”“光学厚度与双外观”“受控动态与色散”三轮可见评审。熟悉此项目的开发者粗估 4–7 人日，包括材质诊断和回归；不是对 Claude 耗时的承诺。若扩展共享背景服务/自定义 shader/HDR，应另估 2–5 人日及设备验证，不能塞进第一次视觉修复。

当前最值得先做的实验顺序：FolderRim 单独关闭 → 取消截白取色边 → 去掉 clear 散射倍率 → 保色透射 → 校准单一光照/外阴影 → 最后加有限色散与交互动效。每步均与本轮安装基线对照，不能同时调十个常数后凭一张暗壁纸截图宣布成功。

本轮已交付可验证的机制分析与实验计划；**尚未证明改进后的产品已经更好看或更快**。产品修改、成对画面、交互回归和用户视觉验收由下一轮 Claude 按方案执行。
