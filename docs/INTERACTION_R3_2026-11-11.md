# YDesk Apps 操作逻辑 R3 — 2026-11-11

用户要求收纳盒置前、桌面自动分类合并为 Files、Apps 与右键菜单只透壁纸，以及关闭收纳盒后回到原位置。本轮保持现有果冻材质参数。

## 行为

- 两个 Apps 页签都先放收纳盒，再放散列应用；保留用户设定的收纳盒顺序。桌面应用快捷方式仍默认平铺。
- 桌面原有文件夹、文档、图片、压缩包、脚本、其他文件和系统项目自动分类合并为 Files。只改虚拟布局，不移动磁盘文件。
- 布局仍采用可被旧版解析的 `YDeskLauncher 1`。保留编号 50 的 Files 定义作为一次性迁移标记；用户改名或解散后不会在重启时被重建。自建收纳盒、手动移出、手动分组、条目名称及排序保留。旧自动类别的显式归属映射到 Files。
- Apps 菜单不再创建 BehindWindows 捕获器；LiquidGlass 只使用 WallpaperSource。全屏底板保持不透明，开关动画只作用于内容，避免动画过程中露出底层应用。收纳盒面板原本即使用壁纸源。
- 打开收纳盒记录父页和稳定编号，关闭时重新定位该编号后回到对应页与格子；右键移动、创建、改名也保留相应概览位置。收纳盒内部页码独立。
- 将回收站状态读取移至单独后台请求，既不阻塞 UI，也不阻塞正在运行的窗口扫描。一个请求未结束时不叠加请求，销毁不等待 Shell 查询；界面使用最近一次成功状态。增加 UI 派发耗时记录，后台工作不会覆盖主线程卡顿定位。

## 验证

- `interaction_model_test.cpp`：Files 默认归属、旧分类迁移、手动分组与移出保留、改名/解散持久化、损坏文件事务性读取、托盘身份与输入法边界通过；ChatGPT 与 ImDisk 的 Dock/Apps 图标像素一致性检查通过。
- `launcher_interaction_test.cpp`：真实 Composition 窗口中验证收纳盒在前、第二页收纳盒打开/关闭后原页原位置、独立内部页、壁纸菜单来源、不透明底板，以及首次打开、旧松开事件、快速重开、切换应用立即隐藏等回归通过。
- `shell_notification_probe_test.cpp`：故意阻塞 Shell 和回收站查询，验证调用方持续响应、单请求、缓存、对象提前销毁安全。
- 第一次旧布局迁移测试因测试文件使用 Windows 文本换行而失败；改用与产品旧版 Save 一致的二进制 LF 序列后通过。未将失败计为成功。
- Computer Use 列表未暴露可操作的 Apps 预览/Dock/状态栏窗口；未绕过工具限制。实际壁纸视觉、菜单首帧和原生快捷键动画仍需用户屏幕验收，测试断言不等于视觉验收。

测试输出及部署记录存放于 `.local/interaction-r3-2026-11-11/`。R2 的原生面板更新保持原状，本轮未再次写入 Windhawk 或重启 Explorer。此前真实运行日志有 Chrome、ChatGPT 和竞技平台的前台确认；SunBrowser 的固定项指向 AdsPower 内部裸执行文件，未运行时曾到达启动等待期限，未猜测或修改其账户/配置参数。完整原生 Jump List 自定义 Tasks 仍是此前范围中的未完成项。

## 更新与回退

使用现有校验、备份、正常退出和启动流程替换应用；部署备份包含存在的 `launcher-layout.tsv`，并检查 `settings.ini`、`dock.tsv` 未被更改。以 `application-deployment.json` 的实际状态和哈希为准。

已于 2026-11-11 05:49（本机时间）安装，主进程 PID 33592；安装 exe SHA-256 为 `83596F24B2EC59655C3BEFFFA01261DF6142290AE1ED6A58C883F4DD01941668`，上一个版本为 `09EB622F2ECB5415D3FBACB9C7893235131C6808D610AC034F4C0DE4B7281CEF`。备份目录：`.local/interaction-r3-2026-11-11/application-backup-20261111-054914`。替换前安装目录没有持久化的 launcher-layout.tsv，当前 Files 采用新默认布局；旧文件迁移由独立测试覆盖。

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r3-2026-11-11'
```

这会退回 R2 最终 exe，保留用户最新布局。旧版仍能解析布局文件，但没有新的隐式 Files 默认规则，未显式分类的文件会散列显示；如需恢复旧分类，应从对应备份单独审阅恢复布局，不能覆盖用户更新后的自定义内容。继续回退 R2 及原生样式的步骤见 `INTERACTION_R2_2026-11-11.md`。
