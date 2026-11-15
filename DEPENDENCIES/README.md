# R1 依赖与原创资源清单

范围：本地开发/运行预览，尚未公开分发。精确包版本和NuGet内容哈希锁在各项目 `packages.lock.json`；[nuget-manifest.json](nuget-manifest.json) 记录已下载包的物理SHA-512、NuGet签名验证、内容哈希对锁文件的核对、nuspec许可声明及本地license/NOTICE文件哈希。重新核验：`& './scripts/Audit-Dependencies.ps1'`。

签名后的nupkg物理文件哈希与锁文件contentHash不是同一个值；核验脚本使用.NET 10官方 `dotnet nuget verify --all` 校验签名，并将其输出的规范化contentHash与锁文件比较，不把两类哈希混淆。[微软CLI说明](https://learn.microsoft.com/en-us/dotnet/core/tools/dotnet-nuget-verify)、[NuGet内容哈希实现](https://github.com/NuGet/NuGet.Client/blob/dev/src/NuGet.Core/NuGet.Packaging/PackageArchiveReader.cs)。

| 项目 | 来源与版本 | 使用/权利边界 |
|---|---|---|
| .NET SDK | Microsoft官方 `dotnet-sdk-10.0.403-win-x64.zip`，300745255字节 | 经用户单独批准解压到 `.tools/dotnet`，仅开发工具；微软发布的SHA-512已核对。不把开发SDK打入产品包。根LICENSE/ThirdPartyNotices保留在SDK目录 |
| Windows App SDK | 官方NuGet `Microsoft.WindowsAppSDK` 2.6.4 | 当前宿主直接依赖；实际NuGet二进制包采用包内Microsoft Software License Terms，不把整个包标成MIT。公开分发前保留适用license/NOTICE并核验分发条款 |
| WinUI及基础组件 | 锁文件中的 `Microsoft.WindowsAppSDK.*` 2.6.4 | 开发/运行依赖；本原型只调用窗口、XAML、Composition/backdrop等需要的能力 |
| Windows SDK BuildTools | 10.0.26100.4654；MSIX工具1.7.251221100 | NuGet构建工具在项目缓存内；没有安装全局Windows SDK，也没有注册MSIX |
| WebView2 / AI / ML / Search / Widgets等传递包 | 精确版本见生成清单 | 来自当前聚合SDK依赖。本原型没有WebView界面、AI模型、网络搜索或Windows Widgets接入；包存在不代表功能启用。后续可评估收窄聚合依赖以减小体积 |
| 字体 | Windows已安装 Segoe UI / Microsoft YaHei UI 等 | 系统字体运行时引用，不复制或分发字体文件 |

SDK ZIP官方来源：<https://builds.dotnet.microsoft.com/dotnet/Sdk/10.0.403/dotnet-sdk-10.0.403-win-x64.zip>；版本/校验来源：<https://builds.dotnet.microsoft.com/dotnet/release-metadata/10.0/releases.json>。SHA-512：

```text
7a114c318fa7f1d9822991b534b2814d0e78386ceda816b371f5141acefe741d87ccb606ede06cadac8f9ac5070e32b708a67bbd1619ff5e5a7858a27874ef48
```

原创资源：`Presentation/IconArt.cs` 的几何图标、蓝色时刻封面均为本轮独立绘制；`ui/themes/`来自已评审设计token；`ui/strings/`是独立中英文本；Catalog中的名称和身份都是虚构演示数据。没有GlassBoard、Mac Island、macOS品牌图标、封面、Shader或参考项目源码进入本产品。

第一方源码最终开源许可证尚由项目所有者决定，本轮没有冒用上游作者或添加最终LICENSE。开发包中的Microsoft/第三方条款独立适用；本清单不声称已完成公开发行审查。
