# R4：顶部空隙、快捷键入口与 Win+N 回退

范围来自用户 2026-11-11 的最新反馈：最大化上方有空隙、状态栏再细一些、Win/Win+S/Win+C 只显示 YDesk；随后要求 Win+N 恢复之前状态，不再擅自更改。没有增加新材质或修改 Apps 分类。

## 顶部空间

只读实测，150% DPI 下状态栏为 `[0,0,2560,51]`，但它的占位辅助窗口在 `[0,72,2560,123]`，工作区 top=123。最大化 Chrome 窗口外框 top=112（包含 11 像素不可见边框）。原因是占位登记先于原任务栏自动隐藏，初次协商计入原任务栏的 72 像素；原检查只判断工作区是否低于占位底边，遗漏了占位整体偏移。

修复在辅助进程发现占位顶部偏移时重新向 Shell 协商，并跳过未变化的位置，不直接覆写全局工作区，也不挪动第三方窗口。状态栏 34 DIP 改为 28 DIP，保留文字大小与已确认的水平间距。部署后实测状态栏和占位窗口均 `[0,0,2560,42]`，工作区 top=42；最大化 Chrome 外框 top=31。上下工作区其余边界保持不变。证据：`geometry-before.json` / `geometry-after.json`。

依据：[SHAppBarMessage](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shappbarmessage) 的占位协商与 GetMonitorInfo 工作区语义，已通过 Context7 查询官方文档。

## Win / Win+S / Win+C

此前 S/C 明确处于交给 Windows 的列表外，不是新版 YDesk 加载失败。现在 OwnStart 开启时接管 S/C，打开并聚焦 YDesk 自带搜索；关闭 OwnStart 时恢复原生。Win+A/N/V/Space/K/P 等及 Ctrl/Alt/Shift 组合保持原路由。Win+X 菜单内的搜索也直接走 YDesk。

原生 Start 回退原先注入 Esc 再等待 120ms，焦点变化时存在误关 YDesk 的风险；现改为隐藏原生 Start/Search 窗口并直接聚焦 YDesk，增加原生窗口显示事件入口。Windows 修饰键按下和释放均仍原样传递，不引入卡住 Win 键的处理。实际 Windows 键菜单遮罩仍依赖系统输入约束，不能以纯路由测试宣称完全没有瞬时闪现。

测试通过：2024 个键/修饰键/左右 Win/OwnStart 组合、100000 个混合事件，以及被阻止遮罩、丢失按键边沿、注入事件、普通输入等既有测试。首轮应用编译发现静态 Win+X 回调访问实例成员的错误，修正回调绑定后重新编译通过；未部署失败构建。

## Win+N 回退

- `notification_glass.h` 从 R2 修改前备份逐字节恢复，SHA-256 `244311A2586B40E40F8C6E1E799EBE73062FE5448A39F65835EC4F17C3AF956D` 与备份一致。
- 通知中心模块的 `NotificationsAtTop`、`ApplyBeacon`、`Shown` 恢复 R2 前行为；移除 R2 新增首帧确认切换与通知横向锚定。保留此前 Win+A 的独立定位代码，其余差异已核对。
- 未再修改 InputSwitcher、Apps、Dock 光学参数，未重启 Explorer。只更新既有控制中心模块 DLL 登记字段及该模块重载时间，保留新旧 DLL 和源文件备份。
- 新模块 `local@ydesk-control-center_0.3.0_063149.dll`，SHA-256 `4FF863981DC55ABED42DDF81D0A39E20C271AC521BE62FA589A61EBE3D8D8F34`，已在 ShellHost 加载。
- 初次验证时通知中心 ShellExperienceHost PID 18204 的 97 个线程全部为 Suspended，仍保留旧模块 `000718.dll`。需要打开通知中心让 Windows 唤醒，之后核对热更新；不得把注册表更新写成通知中心已加载或屏幕验收完成。

## 安装和回退

应用已正常更新并启动，PID 27424，SHA-256 `6FF36539D9DC0F663D77316926F1299FDCFCE5FF2F7A5C46B81DB2C00A08AF3C`。部署记录及完整备份位于 `.local/interaction-r4-2026-11-11/`。设置和 Dock 固定项在更新时校验未改变。

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r4-2026-11-11'
& scripts/Native/Update-InteractionSurfaces.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r4-2026-11-11'
```

这是撤销 R4 的回退命令，会重新启用被用户拒绝的 R2 通知行为；只有用户明确要求撤销本轮时使用。
