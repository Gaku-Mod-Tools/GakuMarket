**简体中文** | [English](USER_GUIDE.en.md) | [日本語](USER_GUIDE.ja.md)

# GakuMarket 使用指南

## 1. 安装准备

### 前置依赖
- Windows 10 / 11（64 位 x64）
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) `>= 1.2.0`（游戏根目录需有 `version.dll`、`WebView2Loader.dll`，以及 `GakuLoader/tools/GakuUpdater.exe`）
- Microsoft Edge WebView2 Evergreen Runtime，且 `GakuLoader/Configs/gakuloader.ini` 的 `[host]` 段保持 `ui=webview2`

### 目录部署
`GakuMarket` 随 `GakuLoader` 官方发布包提供。若手动部署或单独升级，先完全退出游戏，再将 `GakuMarket-*-win-x64.zip` 解压到 `GakuLoader/plugins/`：

```text
<游戏根目录>/
├── gakumas.exe
├── version.dll                              # GakuLoader 宿主
├── WebView2Loader.dll                       # WebView2 SDK loader
└── GakuLoader/
    ├── Configs/
    │   └── gakuloader.ini                   # 宿主配置与 [plugins] 开关
    ├── tools/
    │   └── GakuUpdater.exe                  # 退出期核心更新器
    ├── plugins/
    │   ├── GakuMarket.dll                   # 插件市场本体
    │   └── GakuMarket.UI/                   # WebView2 React 离线前端资源
    │       ├── index.html
    │       └── assets/
    ├── PluginData/
    │   └── gaku.market/                     # 市场自身配置与状态
    │       ├── config.json                  # 代理、镜像、订阅源与包偏好
    │       ├── catalog-cache.json           # 本地目录缓存
    │       ├── autostage-history.json       # 自动缓存历史
    │       ├── receipts/<id>.json           # 安装回执（含 ownedFiles）
    │       ├── manifests/<id>.json          # 已安装版本的清单快照
    │       └── feeds-cache/                 # 订阅源、图标与 README 缓存
    └── Staging/                             # 暂存事务队列
        ├── pending-updates.json             # 待应用操作（gakuloader-staging/1）
        ├── last-apply-result.json           # 最近一次落盘或回滚报告
        ├── downloads/                       # 下载中的临时压缩包
        ├── payloads/<txId>/                 # 已校验解包的待写入文件
        └── backups/<txId>/                  # 执行期临时备份（成功后清理）
```

启动游戏后按 **F1** 打开 `GakuLoader` 窗口，在左侧置顶的系统插件分组选择 **GakuMarket**。界面语言与主题会跟随 `GakuLoader` 的设置自动切换。

---

## 2. 发现插件

打开 **发现插件** 标签页时，GakuMarket 先读取本地 `catalog-cache.json` 显示目录，再按需合并以下来源：

1. `GakuLoader-Registry` 的 `official.json` 与 `curated.json`
2. 用户添加的自定义 HTTPS 订阅源
3. `GakuLoader-Registry` 的 `dist/tagged.json` 快照；快照缺失、超过 48 小时或手动点击 **实时扫描 GitHub** 时，回退到 GitHub API 实时扫描
4. `Mod-Directory` 索引中的兼容项目与衍生仓库

### 搜索筛选
- **搜索框**：按插件名称、ID、作者、维护者、标签或 `owner/repo` 匹配。
- **筛选器**：按来源、渠道（**全部渠道** / **社区** / **第三方**）或标签过滤。
- **排序**：支持 **最近维护**、**最新收录** 和 **名称排序**。
- **刷新目录**：默认读取预构建快照，减少 GitHub API 请求消耗；需要立即检索新仓库时点击 **实时扫描 GitHub**。

### 卡片标识

| 标识 | 含义 |
|---|---|
| **社区** / **第三方** | 发行渠道：社区维护分发或原作者仓库直发 |
| **已审核** / **未审核** | 是否经过 `GakuLoader-Registry` 审核；未审核项安装前需自行核对源码 |
| **未确认** | 仓库提及 `GakuLoader` 但缺少标准 `gakuloader-plugin.json`，兼容性待确认 |
| **暂无可用 Release** | 仓库已声明清单但尚未发布可下载压缩包，只能查看说明，安装按钮禁用 |
| **兼容** / **冲突** / **未声明兼容** | 根据 `compatibility.json`、宿主版本及已安装插件清单计算的结果 |
| **该插件已下架** | 列入 `withdrawn.json` 的高危或迁移包：未安装时阻止安装，已安装时展示推荐替代 |

### 插件详情
点击卡片打开详情弹窗后：
- **文档标签**：可切换 **说明**、**发行说明** 和 **更新日志**。文档按当前界面语言异步拉取，关闭弹窗或按 `Esc` 会取消未完成的网络请求。
- **发布通道与版本锁定**：可为单个插件单独选择 **稳定版** 或 **预发布版**，也可将版本锁定在某一个历史版本，或保持 **跟随通道最新**。

### 安装计划
点击 **安装**、**更新**、**降级** 或 **替换** 后，弹窗会先列出执行计划：
- 自动加入缺失的 **必需** 依赖，并提示 **可选** 推荐包。
- 校验 `minLoaderVersion`、已知冲突以及全文件归属冲突（是否与其他已安装插件的 `ownedFiles[]` 重叠）。
- 若磁盘上已有同名文件但缺少安装回执，会弹出 **覆盖并安装** 确认；确认后才会下载并校验 SHA-256。

---

## 3. 已安装管理

切换到 **已安装** 标签页可管理 `GakuLoader` 本体、常规插件和伴生组件。

### Loader 核心卡片
顶部显示当前 `gakuloader.core` 版本与修订号、`GakuUpdater.exe` 状态（**就绪** 或 **缺失**），以及 **自动**（官方与系统插件后台自动缓存开关）和 **检查并暂存核心更新** 按钮。

### 插件管理
- **启停开关**：直接调用宿主服务修改 `gakuloader.ini` 的 `[plugins]` 段，并同步 F1 面板状态。
- **本地已安装（未接管）**：对于手动放进 `plugins/` 的 DLL，GakuMarket 通过 `GakuPlugin_QueryMetadata` 导出的仓库信息和 PE 版本资源匹配线上条目，提供 **接管** 或 **接管并更新** 按钮。
- **跨源**：已安装插件只从原安装来源检查更新。若同名插件在另一仓库或订阅源有更新，不会自动覆盖，需在详情页点击 **切换来源并更新** 并二次确认。

### 安全卸载
点击 **卸载** 确认后，GakuMarket 仅暂存移除回执 `ownedFiles[]` 中登记的二进制与 UI 资源文件。`GakuLoader/Configs/<id>/`、`GakuLoader/PluginData/<id>/` 和 `GakuLoader/UserData/<id>/` 下的个人配置与数据会保留。如果其他已安装插件将其列为必需依赖，卸载会被拦截并提示先卸载依赖方。

### 应用待处理更新

```mermaid
flowchart LR
    A[点击安装 / 更新 / 卸载] --> B[下载压缩包 + SHA-256 校验 + 安全解包]
    B --> C[写入 Staging/payloads 与 pending-updates.json]
    C --> D{是否涉及核心或锁定文件?}
    D -->|纯插件事务| E[下次启动游戏时 Pre-Load 自动落盘]
    D -->|含 gakuloader.core 或需核心更新器| F[点击 立即重启游戏并应用更新 或勾选 退出时自动应用]
    F --> G[游戏退出后 GakuUpdater.exe 复验 SHA-256 并替换或回滚]
```

- **纯插件变更**：重启游戏即可在插件加载前自动完成写入。
- **核心更新**：需要 `GakuUpdater.exe` 就绪。可点击 **立即重启游戏并应用更新**（会提示未保存进度将丢失），或勾选 **退出时自动应用** 后正常关闭游戏。
- 在变更生效前，可在 **待应用队列** 中点击 **取消** 撤回对应的暂存事务。

---

## 4. 市场设置

### 搜索结果过滤
控制 **发现插件** 页显示哪些分类：**已审核插件**、**未审核插件**、**潜在兼容项目**（以上默认开启）以及 **其它MOD**（默认关闭，开启后显示 `Mod-Directory` 中非 GakuLoader 插件类的相关工具）。

### 网络配置
- **代理模式**：支持 **系统代理**（默认）、**直连（不使用代理）**、**HTTP 代理** 和 **SOCKS5 代理**。选择 HTTP 或 SOCKS5 时填写代理主机（如 `127.0.0.1`）与端口（如 `7890`）。
- **国内加速镜像**：开启后，将 `raw.githubusercontent.com` 的请求改写为 `cdn.jsdelivr.net/gh/...`，将 `github.com` 与 `objects.githubusercontent.com` 下载地址拼接前缀（默认 `https://gh-proxy.com/`）。
- **GitHub 个人访问令牌（PAT）**：用于提高 GitHub API 速率上限。发往任何镜像站的请求均会剥离 `Authorization` 请求头，且在重定向每一跳重新检查目标域名，仅直连官方 GitHub 主机时携带令牌。

### 自定义 HTTPS 订阅源
在 **自定义 HTTPS 订阅源** 区域填写 **订阅源 ID**、**显示名称** 和 `https://` 地址即可添加第三方目录源，支持单独切换启用状态或移除。

---

## 5. 常见问题排查

1. **打开 GakuMarket 提示「桥接服务不可用」**
   - 原因：宿主未启用 WebView2 面板，或缺少运行时组件。
   - 处理：确认通过 `GakuLoader` 启动游戏、游戏根目录存在 `WebView2Loader.dll`、系统已安装 WebView2 Evergreen Runtime，且 `gakuloader.ini` 中 `[host] ui=webview2`。查看 `GakuLoader/Logs/gakuloader.log` 是否记录 `[GakuMarket] Registered gaku.market.web-panel/v1`。
2. **刷新目录失败或快照已过期**
   - 原因：无法直连 GitHub，或匿名请求触发了 GitHub API 速率限制（403/429）。
   - 处理：在 **设置** 中配置系统/本地代理或开启国内加速镜像；若需频繁使用 **实时扫描 GitHub**，补充只读 GitHub PAT。
3. **核心更新无法应用且提示 `GakuUpdater` 缺失**
   - 原因：`GakuLoader/tools/GakuUpdater.exe` 不存在。
   - 处理：从 `GakuLoader` 官方发布包重新补全 `GakuLoader/tools/GakuUpdater.exe` 后再重试更新。
4. **安装时提示「文件归属冲突，无法安装」**
   - 原因：目标文件已被另一已安装插件的回执占用，或与本地未受管文件冲突。
   - 处理：根据报错提示的文件列表，先卸载占用该文件的插件或手动移除冲突文件后重试。
5. **需要确认上次更新是否成功应用或回滚**
   - 处理：检查 `GakuLoader/Staging/last-apply-result.json` 与 `GakuLoader/Logs/gakuloader.log` 中的 `appliedCount`、`failedCount`、`deferredCount` 字段。

[文档索引](README.md) · [返回项目首页](../README.md)
