<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/gakumarket-wordmark-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/gakumarket-wordmark-light.svg">
    <img src="assets/gakumarket-wordmark-light.svg" width="460" alt="GakuMarket: Plugin Marketplace and Atomic Updater for GakuLoader">
  </picture>
</p>

<p align="center"><b>GakuLoader 官方插件市场与原子自更新管理插件</b></p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-513BDF" alt="MIT license"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-513BDF" alt="Windows 10 and 11 x64">
  <img src="https://img.shields.io/badge/GakuLoader-%3E%3D1.2.0-513BDF" alt="GakuLoader >= 1.2.0">
  <img src="https://img.shields.io/badge/UI-WebView2%20React%2019-513BDF" alt="WebView2 React 19">
</p>

<p align="center"><b>简体中文</b> | <a href="README.en.md">English</a> | <a href="README.ja.md">日本語</a></p>

**GakuMarket**（`id: "gaku.market"`、`GAKU_PLUGIN_ROLE_SYSTEM`）是 [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) 的官方系统插件，用于在《学园偶像大师》（PC DMM 版）内发现、安装、更新和卸载插件，并检验压缩包与来源完整性。

[使用指南](docs/USER_GUIDE.md) · [插件兼容指南](docs/PLUGIN_COMPATIBILITY.md) · [安全架构](docs/SECURITY_AND_ARCHITECTURE.md) · [开发参考](docs/DEVELOPMENT_AND_RPC.md) · [全部文档索引](docs/README.md)

---

## 快速上手

### 环境要求
- Windows 10 / 11（64 位 x64）
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) `>= 1.2.0`（游戏根目录需含 `version.dll`、`WebView2Loader.dll` 与 `GakuLoader/tools/GakuUpdater.exe`）
- Microsoft Edge WebView2 Evergreen Runtime，且 `GakuLoader/Configs/gakuloader.ini` 中 `[host] ui=webview2`

### 目录部署
`GakuMarket` 随 `GakuLoader` 官方发布包提供。若手动部署，先完全退出游戏，再将 `GakuMarket-*-win-x64.zip` 解压到 `GakuLoader/plugins/`：

```text
<游戏根目录>/
├── gakumas.exe
├── version.dll
├── WebView2Loader.dll
└── GakuLoader/
    ├── Configs/gakuloader.ini
    ├── tools/GakuUpdater.exe
    ├── plugins/
    │   ├── GakuMarket.dll
    │   └── GakuMarket.UI/
    ├── PluginData/gaku.market/        # 配置、目录缓存与安装回执 receipts/
    └── Staging/                       # 待应用事务队列与 payloads/
```

### 基本操作
1. 启动游戏后按 **F1** 打开 `GakuLoader` 窗口，选择左侧置顶的 **GakuMarket**。
2. 在 **发现插件** 页搜索、筛选或打开详情弹窗（查看说明、兼容性、切换通道），点击 **安装** 预览计划并暂存。
3. 在 **已安装** 页启停插件、接管本地 DLL、卸载或管理 **待应用队列**：
   - 纯插件变更：重启游戏自动应用。
   - 含 `GakuLoader` 核心更新：点击 **立即重启游戏并应用更新**（或勾选 **退出时自动应用** 后正常退出游戏），由 `GakuUpdater.exe` 完成替换。
4. 在 **设置** 页配置代理、国内加速镜像、GitHub PAT、搜索结果类型及自定义 HTTPS 订阅源。

操作细节与常见问题排查见 [使用指南](docs/USER_GUIDE.md)。

---

## 插件开发者如何兼容 GakuMarket

按以下四个步骤即可让自研插件接入 GakuMarket：

1. **添加清单 `gakuloader-plugin.json`**：在仓库根目录与每个 Release ZIP 根目录放置遵循 `gakuloader-plugin/1` 的清单文件（区分 Localify RE 的 `plugin.json`）。
2. **规范打包 GitHub Release**：Tag 使用 SemVer（如 `v1.0.0`），将 DLL 与 `*.UI/` 放在 ZIP 根目录（或 `plugins/` 下），避免路径穿越、受保护宿主文件与 Windows 保留设备名，并附带 `SHA256SUMS.txt`。
3. **导出原生元数据（推荐）**：在 C++ 插件中导出 `GakuPlugin_QueryMetadata`（[GakuPluginMetadata.h](include/GakuPluginMetadata.h)）提供仓库与发布地址，并通过 `GakuPaths`（[GakuPaths.h](include/GakuPaths.h)）将数据保存在 `Configs/<id>/`、`PluginData/<id>/`、`UserData/<id>/`。
4. **开启发现或提交审核**：为仓库添加 GitHub Topic `gakuloader-plugin`（或 `gakumas-plugin` / `gakumas`）即可被自动发现；需要去除「未审核」标识时，向 [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry) 的 `curated.json` 提交 PR。

最小 `gakuloader-plugin.json` 示例：

```json
{
  "schema": "gakuloader-plugin/1",
  "id": "author.my-plugin",
  "kind": "plugin",
  "systemPlugin": false,
  "name": "MyPlugin",
  "summary": "Short description of what the plugin does.",
  "authors": ["YourName"],
  "license": "MIT",
  "links": {
    "repository": "https://github.com/YourName/MyPlugin",
    "issues": "https://github.com/YourName/MyPlugin/issues"
  },
  "compatibility": { "minLoaderVersion": ">=1.2.0", "abiVersion": 1 },
  "release": {
    "provider": "github-releases",
    "assetPattern": "MyPlugin-*-win-x64.zip",
    "checksumAsset": "SHA256SUMS.txt"
  },
  "install": {
    "layout": "plugins-root",
    "entryDll": "MyPlugin.dll",
    "auxiliaryDlls": [],
    "preservePaths": []
  }
}
```

完整字段规范、ZIP 解包限制、ABI 协同与自建订阅源格式见 [插件兼容指南](docs/PLUGIN_COMPATIBILITY.md)。

---

## 源码构建

需要 Windows 10 / 11 x64、Visual Studio 2022（`v143`）或 Visual Studio 2026（`v145`）C++ 桌面工作负载与 Windows SDK，以及 Node.js。

```powershell
# 构建 Release & Debug x64 DLL、前端 UI，并运行全部原生 C++ 与 Vitest 单元测试
.\build.ps1 -Target All -Configuration Both

# 运行文档、清单与链接一致性校验
.\tools\test-docs.ps1
```

离线 UI 预览与 `market.rpc` 方法清单见 [开发参考](docs/DEVELOPMENT_AND_RPC.md)，安全边界与更新状态机见 [安全架构](docs/SECURITY_AND_ARCHITECTURE.md)。

---

## 开源许可证

源码采用 [MIT License](LICENSE)，第三方组件授权说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
