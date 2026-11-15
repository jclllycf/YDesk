# Studio 光学一致性与文字胶囊候选 — 2026-11-09

**验收结果：不合格，已回退。** 用户反馈：“鼠标悬浮后边缘黑框太明显，dock栏折射也不对了。” 用户附图保存在 `.local/studio-refine-2026-11-08/user-rejected-desktop.png`；截图与回退的先后关系未核实。安装版已恢复为 `8E82690CC72586FD015118CD9D080F69C41F75B542EE2DD913BF442F97E9840A`；候选 `CE001A13F0D108E6D3E011C085C668D9BA0E41976E3CD6B0EC262C077BED27EC` 仅保留作诊断材料，不得视为已验收或自行重新部署。以下实验指标和安装记录均为历史证据。

**22:02 更新：用户已授权安装，候选已安装并启动。** 安装版哈希 `CE001A13F0D108E6D3E011C085C668D9BA0E41976E3CD6B0EC262C077BED27EC`；旧版及配置备份位于 `.local/studio-refine-2026-11-08/install-backup-20261109-220157/`。进程及 Dock、状态栏窗口的启动检查通过；真实桌面外观由用户验收。以下实验记录中的“未安装”为部署前状态。

本轮完成项目内候选，未安装。目标是接续两个恢复会话，修正 Studio 移植的剩余差异，并让约 32 DIP 高的名称胶囊保持清楚。当前安装的 YDesk 二进制和 settings.ini 保持原样；最终桌面视觉验收仍由用户完成。

候选文件：`.local/studio-refine-2026-11-08/candidate-dist/ydesk.exe`（文件夹保留最初任务日期）。SHA-256：`CE001A13F0D108E6D3E011C085C668D9BA0E41976E3CD6B0EC262C077BED27EC`。旁边附带 manifest。请通过 `--material-lab` 运行实验，直接双击产品 exe 会进入正常产品启动流程。

## 结果与测量口径

原先“96.6%”来自 4 条探针线上的 913 个像素，不能解读为整幅图的相似度。本次固定上游 GLSL、输入背景、形状位置和 DPI，比较全部像素；玻璃区域与阴影、边缘、抗锯齿区域分别报告。容差通过指一个像素的 R/G/B 三通道误差均不超过 4/255，不是感知相似度。

| 用例／区域 | 像素数 | 旧平均通道误差 | 新平均通道误差 | 旧容差通过率 | 新容差通过率 |
|---|---:|---:|---:|---:|---:|
| Dock，150%，含抗锯齿边缘 | 131,904 | 0.66875 | 0.00846 | 94.9296% | 99.9970% |
| 方形，150%，含抗锯齿边缘 | 88,260 | 0.32031 | 0.01021 | 97.3861% | 99.9989% |
| 方形，亚像素位移 | 88,084 | 0.27906 | 0.01110 | 97.4944% | 99.9614% |
| 小胶囊，原始 Studio 策略 | 11,976 | 1.58141 | 0.01740 | 89.6376% | 99.9833% |

误差单位为 0–255 RGB 通道值。Dock 折射边缘单独统计：MAE 从 0.36166 降至 0.00672，容差通过率 99.9972%；外部阴影 MAE 从 0.71965 降至 0.03488。12 个用例均成功使用 Studio 渲染，没有把回退引擎的输出计为成功。

完整统计、区域定义和误差图见 `.local/studio-refine-2026-11-08/comparison-final/summary.md` 与各用例的 `metrics.json`。对照图 `dock-preview.png` 是同坐标 1:1 裁剪，无图像增强。

## 修正内容

- 补齐中断时尚未接通的四阶段效果图：背景减阴影 → 纵向高斯 → 横向高斯 → 折射与光照。采用与 Studio 相同的有限核，零半径为恒等核。
- 四个 effect 显式设定 `D2D1_PROPERTY_PRECISION=16BPC_FLOAT`，同时保留 transform 的 `SetOutputBuffer`。只设置后者时，阴影中的负 RGB 值在下游被截断，导致模糊后的边缘偏亮。隔离测试中“阴影 + blur 12、无光照”的边缘 MAE 从约 3.689 降至 0.0057。
- 采用线性纹理采样；抗锯齿宽度与 600 DIP 的参考画布一致；阴影在最终合成前保留减法语义，并按低于半个色阶的尾部衰减范围留出绘制空间。
- 处理 Direct2D 无限矩形扩展的整数溢出，检查输入数量和空指针，避免 `SetDrawInfo` 同指针释放问题；效果注册按实际 factory 查询，避免缓存已销毁对象的地址。
- 修正 HLSL 保留字 `linear` 引起的编译失败。最终测试实际调用 HLSL 编译器。

微软明确说明：transform 的 `SetOutputBuffer` 不向下游传播精度，effect 的 `D2D1_PROPERTY_PRECISION` 才会传播。依据：[效果图精度与截断](https://learn.microsoft.com/en-us/windows/win32/direct2d/precision-and-clipping-in-effect-graphs)、[SetOutputBuffer](https://learn.microsoft.com/en-us/windows/win32/api/d2d1effectauthor/nf-d2d1effectauthor-id2d1renderinfo-setoutputbuffer)。本轮通过 Context7 的官方 Direct2D 文档条目查询，并用上述隔离用例验证。

## 名称胶囊

Dock 名称与 GlassTip 使用独立的 `StudioPolicy::Caption`，不改用户导出的预设。32 DIP 高度下：折射厚度由 20 限制至 5.76 DIP，保留约 20.48 DIP 的中央区域；限制位移与色散，R/B 分离上限为 1 个物理像素；亮背景下只压低中央区域亮度，保留色相，并向光学边缘渐变。72 DIP 及以上不做这项缩小适配。

测试使用真实 DirectWrite 字形、Segoe UI Variable Display 12.5 DIP、文字“设置 Settings · 应用 Apps”，覆盖白色、深色和彩条背景及 100%／150%／200% DPI。主图不含 TextFrost、自适应 veil 或文字 halo，因此不能代表旧安装版完整文字栈。

| 背景 | 原始 Studio 最低名义对比度 | 胶囊策略最低名义对比度 |
|---|---:|---:|
| 白色 | 1.14:1 | 4.71:1 |
| 深色 | 20.04:1 | 19.62:1 |
| 彩条 | 1.32:1 | 4.64:1 |

统计仅针对字形覆盖率 ≥ 90% 的核心像素。9 组适配后的核心像素没有低于 4.5:1 的名义对比度；考虑抗锯齿后，实际栅格字形像素的最低值约为 4.19–4.30:1（亮背景）。这些是局部诊断，不能当作 WCAG 认证或人工可读性验收。

查看 `caption-preview.png`；全部图、像素 CSV 和指标位于 `captions-final/`。`*-text-lab-halo.png` 只是 Direct2D 阴影示意，不等同于生产环境的 Composition halo。

## 验证与开销

- 完整 `Build-YDesk.ps1` 通过；只有 `glass_menu.h` / `start_panel.h` 原有的两个未使用成员警告。
- `studio_optics_test` 通过：实际 HLSL 编译、高斯核归一化、小胶囊限制及 Direct2D 无限矩形协议。
- `studio_preset_test` 通过：导出格式、部分预设、无效文件与数值边界。
- 最终产品 exe 通过 `--material-lab` 完成 12 个光学用例、9 个文字用例。参考图由隔离的 headless Chromium + WebGL2 渲染，未使用用户浏览器资料。
- Dock 1200×108 物理像素，A/B/A/B/A/B/A 串行重绘：旧版各轮均值的中位数 0.2705 ms，新版 0.483 ms（约增加 0.2125 ms）；各轮 p95 的中位数 0.461 → 0.805 ms。每轮 70 次，丢弃前 10 次。该值包含 CPU 提交和 GPU 读回等待，不能推断实时桌面帧率、功耗或多显示器开销。

旧基线 `before/ydesk.exe` 的 SHA-256 为 `1C18ADAD4B51A90ADFD155ED33C5ED3F253446E047C0AE27EE7C3B3A6677DDB7`，是前一轮为旧安装版添加离屏计时的实验构建。当前安装版仍为 `8E82690CC72586FD015118CD9D080F69C41F75B542EE2DD913BF442F97E9840A`。本轮早期一次 HLSL 测试失败曾向默认 YDesk 日志追加诊断；之后测试日志已改到项目内。未更改安装二进制或配置，未重启产品或 Explorer，未注入模组。

## 仍有的限制

亚像素位移用例中，抗锯齿窄带仍有 34 个像素超过 4/255（窄带通过率 98.22%，最大误差 25）；少数其他用例也有孤立边界误差。没有宣称逐像素完全相同。测试覆盖了默认、零模糊、blur 12、关闭阴影／光照等组合，未穷举所有预设、HDR、RDP、显示器色彩配置和动画缩放。

参考适配器使用上游未修改的 GLSL（只展开 include），关闭 dither；blur=0 时使用恒等核，避免上游核生成公式的 0/0。参考画布高固定 600 DIP。GLSL 的负数 `pow` 在不同后端可能有差异。预览不验证实时 WGC 捕获、Composition、窗口遮挡、鼠标交互或长时间稳定性。

## 复现、部署与回退

完整脚本位于 `tools/diagnostics/`：`studio_reference_server.py`、`run_studio_reference.cjs`、`render_studio_suite.py`、`score_studio_reference.py`、`render_caption_suite.py`、`preview_studio_results.py`、`benchmark_studio_pair.py`。本轮用了已安装的 Python 3.14（Pillow/NumPy）、Playwright/Chromium 和 Windhawk 附带的 LLVM-mingw；没有安装新工具。

```powershell
# 在本项目目录执行；仅离屏实验，不启动 Dock。
& '.\.local\studio-refine-2026-11-08\candidate-dist\ydesk.exe' --material-lab --caption-shot '.\.local\studio-refine-2026-11-08\captions-final\white-1.5\background.png' --rect '180,111,360,48,24' --scale 1.5 --caption-text '设置 Settings · 应用 Apps' --export '.\.local\studio-refine-2026-11-08\review-repeat'
```

部署仍需本轮明确安装指令；之后可使用已有 `scripts/Native/Install-YDesk.ps1 -Apply` 完成备份与 YDesk 重启。部署后的验证应覆盖名称悬停、GlassTip、亮／暗真实窗口、开合动效和 DPI 切换，并由用户检查外观。该动作没有在本轮执行。

未来若需要恢复名称与提示的旧材质，可设置 `[glass] captions=field` 后重启 YDesk；恢复 Dock 则设置 `dock=field`。二进制回退应使用安装前备份，而不是用实验基线覆盖当前安装。

源码依据：[Liquid Glass Studio 固定提交](https://github.com/iyinchao/liquid-glass-studio/tree/f7b28c36305a862f5cffed3ddd51511cf1204f56)。MIT 许可与来源继续保留在 `THIRD_PARTY_NOTICES.md`。本地 Git 仍为无提交的 `main`，本轮未提交或推送。
