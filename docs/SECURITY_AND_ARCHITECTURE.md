# 安全架构

## 1. 分层架构

```mermaid
flowchart TB
    subgraph Remote["远端数据源（HTTPS）"]
        R1["GakuLoader-Registry (main)<br/>official.json / curated.json / compatibility.json / withdrawn.json"]
        R2["GakuLoader-Registry (dist)<br/>tagged.json / changes.json"]
        R3["Mod-Directory & GitHub API<br/>catalog.json / Topics / Releases / SHA256SUMS.txt"]
        R4["用户自定义 HTTPS 订阅源<br/>custom-feed (gakuloader-registry/1)"]
    end

    subgraph InProc["游戏进程内 (gakumas.exe)"]
        L["version.dll (GakuLoader)<br/>Pre-Load 落盘 / gakuloader.plugin-management/v1 / QuitGuard"]
        M["GakuMarket.dll (System Plugin)<br/>Catalog 聚合 / Origin Pinning / 依赖解析 / Staging 校验"]
        UI["GakuMarket.UI (WebView2 React 19)<br/>gaku.market.web-panel/v1"]
        AT["GakuAutoTools (可选)<br/>market.rpc (gakuautotools.registry/v1)"]
    end

    subgraph OutProc["退出期独立进程"]
        U["GakuLoader/tools/GakuUpdater.exe<br/>等待进程退出 -> 复验 SHA-256 -> 原子替换或回滚"]
    end

    Remote -->|WinHTTP + 镜像/代理/PAT隔离| M
    M <-->|JSON-RPC v1| UI
    M <-->|C ABI| L
    AT -->|market.rpc| M
    L -->|脱离 Job Object 拉起| U
```

---

## 2. 信任边界

### 发行信任根
- **信任根**：发行托管平台（通过 HTTPS TLS 与平台认证访问，如 GitHub）及对应仓库维护者账号构成发行信任根。GakuLoader 生态不额外维护独立于平台之外的离线私钥签名与公钥轮换机制。
- **SHA-256 作用**：`SHA256SUMS.txt` 与订阅源提供的摘要用于校验下载与解包完整性（检测传输损坏、截断或清单不一致），不替代发行源身份认证。

### 五级可信等级
客户端按订阅配置决定最终等级（排名数值越小可信度越高）：

| 排名 | 来源等级 | 数据源 | 规则 |
|---|---|---|---|
| 0 | `official` | 内置基线 + `official.json` | 包含 `gakuloader.core` 与 `gaku.market`，默认支持后台自动暂存更新（可关闭） |
| 1 | `curated` | `curated.json` | 经 PR 人工校验后收录的社区与配套插件 |
| 2 | `custom-feed` | 用户添加的 HTTPS 订阅源 | 支持可选 `expectedSha256` 校验 |
| 3 | `github-discovered` | `dist/tagged.json` / GitHub 扫描 / `Mod-Directory` | 标记为未审核，安装前需用户自行核验源码 |
| 4 | `local-manual` | 本地 `GakuLoader/plugins/` 手动放置的 DLL | 通过 ABI 元数据或 PE 版本识别，可手动接管 |

远端 JSON（无论在 `gakuloader-plugin.json` 还是自定义订阅源中）无法将自身标为 `official`；`ParseFeedJsonText` 始终按客户端赋予的 `authoritativeTier` 写入等级。

---

## 3. Origin Pinning

通过 GakuMarket 安装的包会在 `GakuLoader/PluginData/gaku.market/receipts/<id>.json` 保存安装回执（`schema: "gakuloader-receipt/1"`），记录 `originTier`、`originFeedId`、`originUrl`、`repoFullName`、`version`、`revision`、`sha256`、`entryDll`、`auxiliaryDlls` 与 `ownedFiles[]`。

检查更新时，`CheckOriginPinning` 核对候选来源是否与回执一致。若存在来自不同仓库或不同订阅源的更新，默认拦截静默覆盖，需用户在详情页显式确认切换来源。

---

## 4. 文件所有权防护

暂存安装或更新前，`PreparePackageInstallOrUpdate` 会对照所有其他回执的 `ownedFiles[]` 与磁盘文件：
- 若目标文件路径已被其他受管包占有，直接阻止安装并列出冲突文件与占用包 ID。
- 若磁盘上存在未登记回执的同名文件，需用户显式确认覆盖（`confirmReplace`）后才继续。

---

## 5. 网络凭据隔离

网络层由 `MarketNetwork.cpp`（`WinHttpTransport`）实现：
- **代理模式**：`system`（系统/自动代理）、`direct`（直连）、`http`（`host:port`）、`socks5`（`host:port`）。
- **国内加速镜像改写**：
  - `https://raw.githubusercontent.com/<owner>/<repo>/<branch>/<path>` 改写为 `https://cdn.jsdelivr.net/gh/<owner>/<repo>@<branch>/<path>`
  - `https://github.com/...` 与 `https://objects.githubusercontent.com/...` 拼接 `<mirrorPrefix>`（默认 `https://gh-proxy.com/`）
- **GitHub PAT 隔离**：
  - 设置 `WINHTTP_DISABLE_REDIRECTS`，手动跟踪最多 6 跳重定向，并在每一跳重新调用 `ShouldSendAuthHeader()`。
  - 只要 `usedMirror == true`，或目标主机不属于直连白名单（`api.github.com`、`github.com`、`raw.githubusercontent.com`），均不附带 `Authorization: Bearer <PAT>` 请求头。

---

## 6. ZIP 解包校验

`MarketZip.cpp` 在提取压缩包时执行三层安全校验：
1. 仅支持 Store (`0`) 与 Deflate (`8`) 压缩方式，核对 CRC-32 与解压前后字节大小。
2. 校验相对路径：拒绝空路径、超长路径（>512）、绝对路径、盘符 `:`、控制字符、通配/非法字符、`.` / `..` 穿越、尾随空格/点以及 Windows 保留设备名（`CON`, `PRN`, `AUX`, `NUL`, `COM1-9`, `LPT1-9`）。
3. `MapArchivePathToTarget` 强制限制落盘范围：
   - `plugin` / `system-plugin` / `component` 只允许写入 `plugins/`（自动剥离 `plugins/` 或 `GakuLoader/plugins/` 前缀，禁止写入 `GakuLoader/` 其他受保护目录及 `version.dll` / `WebView2Loader.dll` / `GakuUpdater.exe` / `gakuloader.ini`），且压缩包必须包含期望的 `entryDll`。
   - `loader` 只允许写入白名单文件：`version.dll`、`WebView2Loader.dll`、`LICENSE`、`THIRD_PARTY_NOTICES.md`、`LICENSES/*`、`deps/*` 与 `GakuLoader/tools/GakuUpdater.exe`。

---

## 7. 双阶段原子落盘

所有安装、更新和卸载均先写入 `GakuLoader/Staging/pending-updates.json`（`schema: "gakuloader-staging/1"`）与 `Staging/payloads/<txId>/`，不直接覆盖运行中的 DLL：

1. **阶段 A：启动前落盘（`GakuLoader` Pre-Load）**
   - 在 `GakuLoader` 初始化完成、`ActivatePlugins()` 加载插件前扫描 `pending-updates.json`。
   - 对仅涉及插件且不标记 `requiresCoreUpdater` 的事务，依次执行预校验、备份旧文件、原子替换或删除、更新回执与清单、清理暂存；失败时逆序恢复备份。
2. **阶段 B：退出期落盘（`GakuUpdater.exe`）**
   - 队列中包含 `gakuloader.core` 或标记 `requiresCoreUpdater` 的事务时，启动前保持延迟状态，在游戏退出前由 `GakuLoader` 脱离作业对象拉起 `GakuLoader/tools/GakuUpdater.exe`。
   - `GakuUpdater.exe` 等待 `gakumas.exe` 与 `UnityCrashHandler64.exe` 退出，清理锁文件并复验暂存文件 SHA-256、白名单和重解析点（`FILE_ATTRIBUTE_REPARSE_POINT`）防护；更新自身时先重命名为 `GakuUpdater.exe.old` 再写入新文件。
   - 执行结果写入 `GakuLoader/Staging/last-apply-result.json`。
