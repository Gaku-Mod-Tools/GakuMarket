# 插件兼容指南

让一个插件兼容 GakuMarket 分四个层次，可根据开发阶段逐步补齐：

| 等级 | 接入内容 | 在 GakuMarket 中的表现 |
|---|---|---|
| **L1：可被发现** | 为 GitHub 仓库添加 Topic（推荐 `gakuloader-plugin`），或列入 `Mod-Directory` | 进入「发现插件」目录并展示仓库信息，标记为未审核或潜在兼容 |
| **L2：可安装与更新** | 在仓库根目录与 Release ZIP 根目录放置 `gakuloader-plugin.json`，按规范打包 ZIP 并附带 `SHA256SUMS.txt` | 支持下载、SHA-256 校验、安全安装、升降级、依赖/冲突检查、多语种 README 与图标展示 |
| **L3：运行态协同** | 导出 `GakuPlugin_QueryMetadata`（可选 `GakuPlugin_QueryRole`），使用 `GakuPaths` 读写数据，填写 PE 版本资源 | 手动放入 `plugins/` 的 DLL 也能匹配到来源仓库与修订号，并支持一键接管 |
| **L4：精选收录** | 向 `GakuLoader-Registry` 的 `curated.json` 提交 PR 并通过校验 | 升级为 **已审核** 状态，默认展示且不再提示未审核警告 |

---

## 1. 编写 `gakuloader-plugin.json`

为避免与 Localify RE 生态的 `plugin.json` 冲突，GakuLoader 插件统一使用 `gakuloader-plugin.json`。该文件需同时放置在：
1. GitHub 仓库默认分支根目录
2. 每个 Release ZIP 压缩包根目录

### 清单示例

```json
{
  "schema": "gakuloader-plugin/1",
  "id": "author.my-plugin",
  "kind": "plugin",
  "systemPlugin": false,
  "name": "MyPlugin",
  "localizedNames": {
    "zh-CN": "我的插件",
    "en": "MyPlugin",
    "ja": "マイプラグイン"
  },
  "summary": "Short one-line description of what the plugin does.",
  "localizedSummaries": {
    "zh-CN": "面向学园偶像大师的功能插件简介。",
    "zh-TW": "面向學園偶像大師的功能外掛簡介。",
    "en": "Short one-line description of what the plugin does.",
    "ja": "学園アイドルマスター向けのプラグイン概要。"
  },
  "localizedReadmes": {
    "zh-CN": "README.md",
    "en": "README.en.md",
    "ja": "README.ja.md",
    "default": "README.md"
  },
  "authors": ["YourName"],
  "maintainers": ["YourName"],
  "license": "MIT",
  "categories": ["utility"],
  "tags": ["gakumas", "gakuloader-plugin"],
  "icon": "assets/icon-light.svg",
  "iconDark": "assets/icon-dark.svg",
  "links": {
    "repository": "https://github.com/YourName/MyPlugin",
    "issues": "https://github.com/YourName/MyPlugin/issues",
    "homepage": "https://github.com/YourName/MyPlugin"
  },
  "compatibility": {
    "minLoaderVersion": ">=1.2.0",
    "abiVersion": 1
  },
  "dependencies": [
    {
      "id": "gaku.burst-bridge",
      "versionRange": ">=0.4.0",
      "kind": "optional"
    }
  ],
  "conflicts": [],
  "release": {
    "provider": "github-releases",
    "assetPattern": "MyPlugin-*-win-x64.zip",
    "prereleaseAssetPattern": "MyPlugin-*-win-x64.zip",
    "checksumAsset": "SHA256SUMS.txt"
  },
  "install": {
    "layout": "plugins-root",
    "entryDll": "MyPlugin.dll",
    "auxiliaryDlls": ["MyPlugin.Helper.dll"],
    "preservePaths": []
  }
}
```

### 字段校验规范

以下约束以 `MarketCatalog.cpp` 中的解析实现为准：

| 字段 | 必填 | 约束说明 |
|---|---|---|
| `schema` | 是 | 必须为 `"gakuloader-plugin/1"` |
| `id` | 是 | 2–64 个字符，匹配 `^[a-z0-9][a-z0-9._-]{1,63}$`（禁止 `..` 与末尾 `.`），须与 `GakuPluginDescriptor.id` 一致 |
| `kind` | 是 | `"plugin"` \| `"system-plugin"` \| `"component"` \| `"loader"`。一般插件填 `"plugin"`；不独立激活的伴生库或资源包填 `"component"` |
| `systemPlugin` | 建议 | 仅 `kind` 为 `"system-plugin"` 时为 `true`；`"component"` 强制按 `false` 处理 |
| `name` / `localizedNames` | 是 | 默认名称及各语言显示名 |
| `summary` / `localizedSummaries` | 建议 | 一行简介。语言键支持 `zh-CN` / `zh-Hans`、`zh-TW` / `zh-Hant`、`en`、`ja` |
| `localizedReadmes` | 建议 | 仓库内相对路径映射，禁止 `..` 与绝对路径 |
| `icon` / `iconDark` | 可选 | 仓库内相对路径或 `https://` URL，分别对应浅色与深色主题 |
| `revision` | 可选 | 非负整数。同一 SemVer 版本需要重新打包发布时，递增 `revision` 即可触发更新识别 |
| `distributionChannel` | 可选 | `"author"` 或 `"community"` |
| `upstream` | 可选 | Fork 或二次移植仓库建议填写 `{"repository": "https://github.com/...", "relationship": "fork", "authors": [...], "baseVersion": "..."}` |
| `compatibility` | 建议 | `minLoaderVersion` 支持 SemVer 范围（裸版本号等价于 `>=`）；`abiVersion` 为 `1` |
| `dependencies` | 可选 | `[{"id": "...", "versionRange": ">=0.4.0", "kind": "required" \| "optional"}]` |
| `conflicts` | 可选 | `[{"id": "...", "versionRange": "*", "reason": "..."}]` |
| `release` | 建议 | `provider` 支持 `"github-releases"` 或 `"gitee-releases"`；`assetPattern` / `prereleaseAssetPattern` 支持 `*` 与 `?` 通配符（大小写不敏感）；`checksumAsset` 默认 `"SHA256SUMS.txt"` |
| `install` | 是 | `plugin` / `system-plugin`：`layout` 必须为 `"plugins-root"`，`entryDll` 必须为纯 `.dll` 文件名。`component`：`layout` 必须为 `"plugins-root"`，`entryDll` 可为空或纯 `.dll` 文件名。`auxiliaryDlls` 声明随包附带的辅助 DLL；`preservePaths` 声明升级/卸载时保留的相对路径 |

远端清单或第三方订阅源不能自行声明 `official` 等级，可信等级由客户端配置决定。

---

## 2. 打包 GitHub Release

### 版本命名规则
- Tag 建议使用标准 SemVer（如 `v1.0.0` 或 `v1.1.0-rc.1`）；在 GitHub Release 勾选 Pre-release 后，会进入 Market 的预发布通道。
- ZIP 文件名须匹配 `release.assetPattern`。
- 若仓库已有合法 `gakuloader-plugin.json` 但尚未发布 Release，Market 仍会展示卡片与详情页，仅禁用安装按钮。

### ZIP 压缩包目录结构

建议直接将产物放在 ZIP 根目录，并附带同版本的 `gakuloader-plugin.json`：

```text
MyPlugin-v1.0.0-win-x64.zip
├── gakuloader-plugin.json         # 解包校验用，不写入 plugins/
├── MyPlugin.dll                   # 与 install.entryDll 一致
├── MyPlugin.Helper.dll            # 对应 install.auxiliaryDlls（如有）
└── MyPlugin.UI/                   # WebView2 离线前端目录（如有）
    ├── index.html
    └── assets/
```

解包器（`MarketZip.cpp`）执行以下校验与路径映射：
- **允许前缀**：包内路径可平铺在根目录，或放在 `plugins/` / `GakuLoader/plugins/` 下（会自动剥离前缀）；写入 `GakuLoader/` 下其他目录会被拒绝。
- **元数据文件**：根目录的 `gakuloader-plugin.json` 与 `SHA256SUMS.*` 提取校验后不会复制到 `plugins/`。
- **受保护文件**：插件与组件压缩包不得包含 `version.dll`、`WebView2Loader.dll`、`GakuUpdater.exe` 或 `gakuloader.ini`。
- **路径与压缩限制**：仅支持 Store (`0`) 与 Deflate (`8`)；拒绝 `..` 路径穿越、盘符（`C:`）、UNC 路径、控制字符、尾随空格/点、Windows 保留设备名（`CON`, `PRN`, `AUX`, `NUL`, `COM1-9`, `LPT1-9`）、符号链接与重解析点。

### 生成 `SHA256SUMS.txt`
在 Release 附件中加入 `SHA256SUMS.txt`，采用标准 `sha256sum` 文本格式：

```text
e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  MyPlugin-v1.0.0-win-x64.zip
```

PowerShell 生成命令：
```powershell
$zip = "MyPlugin-v1.0.0-win-x64.zip"
$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLowerInvariant()
"$hash  $zip" | Set-Content -Encoding ascii "SHA256SUMS.txt"
```

### 详情弹窗 README 排版注意点
GakuMarket 的详情弹窗使用 `react-markdown` + `remark-gfm` 渲染 README，有以下限制：
- 不解析原始 HTML 块（如 `<div align="center">`、`<picture>`）与 Mermaid 代码块。
- 图片仅支持 `https://` 绝对 URL；相对路径图片和相对文档链接在游戏内弹窗中不会作为可点击链接跳转。

希望 README 在游戏内弹窗中保持整洁阅读体验时，正文使用标准 GFM 语法（标题、列表、表格、代码块）即可。

---

## 3. 原生 C++ 插件 ABI 协同

除静态清单外，插件 DLL 建议配合以下原生接口（头文件见 [include/](../include/)）：

1. **导出 `GakuPlugin_QueryMetadata`**（[GakuPluginMetadata.h](../include/GakuPluginMetadata.h)）
   - 向 GakuMarket 提供运行时的 `repositoryUrl`、`releaseUrl`、`issuesUrl`、`originalAuthor`、`maintainers`、`localizedSummaries`、`minLoaderVersion`、`auxiliaryDlls`、`license` 与 `hasRevision` / `revision`。
   - 用户手动把 DLL 放进 `plugins/` 时，GakuMarket 依赖这些字段匹配线上仓库并提供「接管」入口。
   - 该函数在 Loader Lock 外紧接 `GakuPlugin_Query` 调用，不得初始化 IL2CPP、UI、Hook 或工作线程，所有返回指针须指向静态或模块生命周期内存。
2. **导出 `GakuPlugin_QueryRole`**（[GakuPluginManagement.h](../include/GakuPluginManagement.h)）
   - 常规插件无需导出；仅系统插件返回 `GAKU_PLUGIN_ROLE_SYSTEM`。
3. **PE 版本资源与目录隔离**
   - 在 `.rc` 中填入 `ProductVersion` / `FileVersion`，未导出 ABI 版本时 Market 会读取 PE 资源作为版本回退。
   - 通过 `gakuloader.paths`（[GakuPaths.h](../include/GakuPaths.h)）将配置与数据写入 `Configs/<id>/`、`PluginData/<id>/` 和 `UserData/<id>/`。升级与卸载默认保留这三个目录。

---

## 4. 发现渠道

### GitHub Topics 自动发现
为仓库添加以下 Topic 之一即可被 `GakuLoader-Registry` 的 `dist` 分支定时巡检或客户端实时扫描发现：
- `gakuloader-plugin`（推荐）
- `gakumas-plugin`
- `gakumas`

### 提交 PR 进入精选源 `curated.json`
要获得 **已审核** 标识，需向 [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry) 提交 PR：

1. 本地校验你的清单文件（需 Node.js >= 20）：
   ```bash
   node scripts/validate-registry.mjs --manifests path/to/your/gakuloader-plugin.json
   ```
2. 将包条目加入 `curated.json`（包含 `manifestUrl`、`verifiedAt`、`addedAt`、`distributionChannel`、`compatibility`、`release`、`install` 等）。
3. 运行全量校验与测试：
   ```bash
   node scripts/validate-registry.mjs
   npm test
   ```

### 自建第三方 HTTPS 订阅源
团队或个人自托管源只需通过 `https://` 提供 `gakuloader-registry/1` JSON 文件，用户即可在 **设置** 页订阅：

```json
{
  "schema": "gakuloader-registry/1",
  "feed": "my-team-feed",
  "updatedAt": "2026-12-10T00:00:00Z",
  "packages": [
    {
      "id": "author.my-plugin",
      "kind": "plugin",
      "name": "MyPlugin",
      "summary": "Short description.",
      "authors": ["YourName"],
      "license": "MIT",
      "repository": "https://github.com/YourName/MyPlugin",
      "manifestUrl": "https://raw.githubusercontent.com/YourName/MyPlugin/main/gakuloader-plugin.json",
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
  ]
}
```

### 兼容性覆盖
维护者可在 `GakuLoader-Registry/compatibility.json` 中针对特定宿主版本或插件组合记录 `compatible` / `conflict` 状态与多语种说明。

### 下架列表
列入 `GakuLoader-Registry/withdrawn.json` 的包会阻止未安装用户安装，并在已安装列表显示风险提示与替代插件。
