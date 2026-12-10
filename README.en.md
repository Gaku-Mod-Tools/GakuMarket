<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/gakumarket-wordmark-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/gakumarket-wordmark-light.svg">
    <img src="assets/gakumarket-wordmark-light.svg" width="460" alt="GakuMarket: Plugin Marketplace and Atomic Updater for GakuLoader">
  </picture>
</p>

<p align="center"><b>Official Plugin Marketplace &amp; Atomic Self-Update Manager for GakuLoader</b></p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-513BDF" alt="MIT license"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-513BDF" alt="Windows 10 and 11 x64">
  <img src="https://img.shields.io/badge/GakuLoader-%3E%3D1.2.0-513BDF" alt="GakuLoader >= 1.2.0">
  <img src="https://img.shields.io/badge/UI-WebView2%20React%2019-513BDF" alt="WebView2 React 19">
</p>

<p align="center"><a href="README.md">简体中文</a> | <b>English</b> | <a href="README.ja.md">日本語</a></p>

**GakuMarket** (`id: "gaku.market"`, `GAKU_PLUGIN_ROLE_SYSTEM`) is the official system plugin for [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader). It handles plugin discovery, installation, updates, uninstallation, and archive verification inside *Gakuen Idolmaster* (PC DMM).

[User Guide](docs/USER_GUIDE.en.md) · [Compatibility Guide](docs/PLUGIN_COMPATIBILITY.md) · [Security Architecture](docs/SECURITY_AND_ARCHITECTURE.md) · [Developer Reference](docs/DEVELOPMENT_AND_RPC.md) · [Docs Index](docs/README.en.md)

*(Developer and security specifications under `docs/` remain in Simplified Chinese.)*

---

## Quick Start

### Requirements
- Windows 10 / 11 x64
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) `>= 1.2.0` (`version.dll`, `WebView2Loader.dll`, and `GakuLoader/tools/GakuUpdater.exe`)
- Microsoft Edge WebView2 Evergreen Runtime, with `ui=webview2` under `[host]` in `GakuLoader/Configs/gakuloader.ini`

### Directory Layout
`GakuMarket` ships with official `GakuLoader` releases. To install manually, close the game completely and extract `GakuMarket-*-win-x64.zip` into `GakuLoader/plugins/`:

```text
<Game Root>/
├── gakumas.exe
├── version.dll
├── WebView2Loader.dll
└── GakuLoader/
    ├── Configs/gakuloader.ini
    ├── tools/GakuUpdater.exe
    ├── plugins/
    │   ├── GakuMarket.dll
    │   └── GakuMarket.UI/
    ├── PluginData/gaku.market/        # Config, catalog cache & install receipts/
    └── Staging/                       # Pending transaction queue & payloads/
```

### Basic Workflow
1. Launch the game, press **F1** to open `GakuLoader`, and select **GakuMarket** from the pinned system-plugin section.
2. In **Discover**, search, filter, inspect READMEs and compatibility badges, choose `Stable` or `Pre-release`, and click **Install** to review the plan and stage files.
3. In **Installed**, toggle plugins, adopt unmanaged local DLLs, uninstall (user data is kept), or manage **Pending updates**:
   - Pure-plugin changes apply automatically on the next game launch.
   - Core loader updates require `GakuUpdater.exe`: click **Restart now to apply** or exit the game cleanly with **Apply on exit** enabled.
4. In **Settings**, configure System/HTTP/SOCKS5 proxies, China mirrors, GitHub PAT, search result types, and **Custom HTTPS feeds**.

---

## Making Your Plugin Compatible with GakuMarket

1. **Add `gakuloader-plugin.json`**: Place a `gakuloader-plugin/1` manifest in both your repository root and the root of each Release ZIP (distinct from Localify RE's `plugin.json`).
2. **Package clean GitHub Releases**: Tag releases with SemVer (`v1.0.0`), place DLLs and `*.UI/` at the ZIP root (or under `plugins/`), avoid path traversal, reserved Windows device names, and protected loader files, and attach `SHA256SUMS.txt`.
3. **Export native metadata (recommended)**: Export `GakuPlugin_QueryMetadata` ([GakuPluginMetadata.h](include/GakuPluginMetadata.h)) so GakuMarket can match manually installed DLLs to your repo, and store user files via `GakuPaths` ([GakuPaths.h](include/GakuPaths.h)) inside `Configs/<id>/`, `PluginData/<id>/`, and `UserData/<id>/`.
4. **Enable discovery or submit a curated PR**: Add the `gakuloader-plugin` (or `gakumas-plugin` / `gakumas`) GitHub topic for automatic indexing, or open a PR to `curated.json` in [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry) for reviewed status.

Minimal `gakuloader-plugin.json`:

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

---

## Building from Source

Requires Windows 10 / 11 x64, Visual Studio 2022 (`v143`) or 2026 (`v145`) C++ desktop workload with Windows SDK, and Node.js.

```powershell
# Build Release & Debug x64 DLLs, frontend UI, and run all native & frontend tests
.\build.ps1 -Target All -Configuration Both

# Verify documentation, manifests, and internal links
.\tools\test-docs.ps1
```

---

## License

Licensed under the [MIT License](LICENSE). Third-party notices are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
