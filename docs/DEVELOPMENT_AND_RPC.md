# 开发参考

## 1. 仓库目录结构

```text
GakuMarket/
├── assets/                     # 浅色/深色 SVG 图标与品牌字标
├── docs/                       # 使用指南、开发者兼容规范与架构文档
├── frontend/                   # React 19 + TypeScript + Tailwind + Vite 面板
│   ├── src/
│   │   ├── components/         # DiscoverView / InstalledView / SettingsView / DetailModal 等
│   │   ├── bridge/             # WebView2 与 Mock 通信桥接
│   │   ├── i18n.ts             # 四语词典（zh-CN / zh-TW / en / ja）
│   │   └── mock.ts             # 浏览器预览模式模拟数据
│   └── build.ps1               # 前端构建与资源拷贝脚本
├── include/                    # GakuLoader-API 公共 C ABI 头文件镜像
├── src/                        # 原生 C++20 插件源码
│   ├── GakuMarketPlugin.cpp    # 插件入口、Metadata/Role 导出与宿主服务连接
│   ├── MarketCatalog.*         # 多源聚合、Manifest 校验、依赖解析、回执与缓存
│   ├── MarketNetwork.*         # WinHTTP 代理、镜像改写与 PAT 凭据隔离
│   ├── MarketStaging.*         # 事务队列、SHA-256 校验、自动缓存与卸载逻辑
│   ├── MarketWebPanel.*        # WebView2 JSON-RPC 桥接服务端
│   └── MarketZip.*             # ZIP 解析与安全提取
├── tests/                      # 原生 C++ 单元测试（test_gakumarket.cpp）与 run_tests.ps1
├── tools/                      # 文档与清单一致性校验脚本（test-docs.ps1）
├── build.ps1                   # 构建 Native DLL、Frontend UI 并运行测试
└── gakuloader-plugin.json      # GakuMarket 自身清单
```

---

## 2. 本地构建

### 前置环境
- Windows 10 / 11（64 位 x64）
- Visual Studio 2022（MSVC `v143`）或 Visual Studio 2026（MSVC `v145`），勾选「使用 C++ 的桌面开发」工作负载与 Windows SDK
- Node.js（推荐 v22 / v24）与 npm

### PowerShell 构建脚本

```powershell
# 构建 Release 与 Debug x64 DLL、前端 UI，并运行全部原生 C++ 与前端 Vitest 测试
.\build.ps1 -Target All -Configuration Both

# 仅构建 Release 原生 DLL（输出 build/native/GakuMarket.dll）
.\build.ps1 -Target Runtime -Configuration Release

# 仅构建前端离线资源（输出 build/native/GakuMarket.UI/）
.\build.ps1 -Target Frontend -Configuration Release

# 仅运行原生与前端单元测试
.\build.ps1 -Target Tests

# 校验文档、gakuloader-plugin.json、示例 JSON 与内部链接
.\tools\test-docs.ps1
```

### 前端离线预览

```powershell
cd frontend
npm run dev:preview   # 启动 Vite 预览（加载 ?preview=1 模拟数据）
npm run typecheck     # TypeScript 类型检查
npm run test          # 运行 Vitest 单元测试
```

---

## 3. 公共 ABI 头文件同步

`include/` 存放来自 `GakuLoader-API` 的公共 C ABI 头文件（`GakuPlugin.h`、`GakuPluginMetadata.h`、`GakuPluginManagement.h`、`GakuWebPanel.h`、`GakuPaths.h`、`GakuLanguage.h`、`GakuAutoToolsRegistry.h`）。上游头文件变更后，在工作区根目录使用 `sync-gakuloader-api.ps1` 检查并同步，不要单独手工修改本地副本。

---

## 4. `market.rpc` 接口

当宿主同时加载 `GakuAutoTools`（`gakuautotools.registry/v1`）时，`GakuMarket` 会注册工具 **`market.rpc`**（在 `GakuAutoTools` MCP 中对应 **`gaku_market_rpc`**），把 JSON-RPC v1 请求转发给 `MarketWebPanel::Bridge`。

### 调用格式

```json
{
  "method": "state.get",
  "params": {}
}
```

### 方法清单

以下是 `MarketWebPanel.cpp` 支持的全部 JSON-RPC 方法：

| 方法名 | 类别 | 用途 |
|---|---|---|
| `bridge.hello` | 桥接 | 握手并返回支持的 RPC 方法列表 |
| `bridge.ping` | 桥接 | 连通性探测（返回 `{"pong":true}`） |
| `appearance.get` | 宿主外观 | 读取宿主当前主题索引与 `uiScale` |
| `shell.setTextInputActive` | 宿主交互 | 上报输入框聚焦状态（`active: bool`） |
| `state.get` | 状态快照 | 返回配置、目录、本地插件、回执、暂存队列与自动缓存历史 |
| `catalog.refresh` | 目录 | 刷新目录（支持 `forceLiveScan`、`forceHttpRefresh`） |
| `catalog.getDetail` | 目录 | 异步拉取插件多语种 README 与 Changelog（支持 `packageId`、`repoFullName`、`lang`） |
| `catalog.cancelDetail` | 目录 | 按 `requestId` 取消进行中的详情请求 |
| `package.planInstall` | 包管理 | 生成安装、更新或降级计划（含依赖与冲突结果） |
| `package.install` | 包管理 | 下载校验并暂存安装/更新/降级（支持 `channel`、`version`、`confirmOriginSwitch`、`confirmReplace`） |
| `package.uninstall` | 包管理 | 暂存卸载受管插件（保留 `Configs/`、`PluginData/`、`UserData/`） |
| `package.setEnabled` | 包管理 | 修改 `gakuloader.ini` `[plugins]` 启用状态 |
| `package.setPreferences` | 包管理 | 保存单包发布通道与版本锁定 |
| `package.switchOrigin` | 包管理 | 确认切换插件更新来源（Origin Pinning） |
| `updates.stageAllOfficial` | 更新 | 检查并暂存 `official` 与系统插件更新 |
| `updates.armOnExit` | 更新 | 设置是否在退出时启动 `GakuUpdater.exe`（`armed: bool`） |
| `updates.applyNow` | 更新 | 请求宿主安全退出并立即应用待处理更新 |
| `updates.cancelStaged` | 更新 | 按 `txId` 取消暂存事务（传空则清空队列） |
| `feeds.list` | 订阅源 | 列出自定义 HTTPS 订阅源 |
| `feeds.add` | 订阅源 | 添加自定义 HTTPS 订阅源（`id`、`name`、`url`） |
| `feeds.update` | 订阅源 | 修改自定义订阅源的启用状态或 URL |
| `feeds.remove` | 订阅源 | 移除指定自定义订阅源 |
| `settings.update` | 设置 | 更新代理模式、镜像前缀、GitHub PAT 与搜索结果分类开关 |
| `link.open` | 外部链接 | 调用 `ShellExecuteW` 打开 `http://` 或 `https://` 链接 |
