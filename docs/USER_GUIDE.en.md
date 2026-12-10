[简体中文](USER_GUIDE.md) | **English** | [日本語](USER_GUIDE.ja.md)

# GakuMarket User Guide

## 1. Installation Setup

### Prerequisites
- Windows 10 / 11 (64-bit x64)
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) `>= 1.2.0` (`version.dll`, `WebView2Loader.dll`, and `GakuLoader/tools/GakuUpdater.exe` in the game root)
- Microsoft Edge WebView2 Evergreen Runtime, with `ui=webview2` under `[host]` in `GakuLoader/Configs/gakuloader.ini`

### Directory Layout
`GakuMarket` ships with official `GakuLoader` releases. To install manually or upgrade separately, exit the game completely and extract `GakuMarket-*-win-x64.zip` into `GakuLoader/plugins/`:

```text
<Game Root>/
├── gakumas.exe
├── version.dll                              # GakuLoader host
├── WebView2Loader.dll                       # WebView2 SDK loader
└── GakuLoader/
    ├── Configs/
    │   └── gakuloader.ini                   # Host config & [plugins] toggles
    ├── tools/
    │   └── GakuUpdater.exe                  # Exit-time core updater
    ├── plugins/
    │   ├── GakuMarket.dll                   # Plugin marketplace binary
    │   └── GakuMarket.UI/                   # WebView2 React offline frontend assets
    │       ├── index.html
    │       └── assets/
    ├── PluginData/
    │   └── gaku.market/                     # Marketplace config & state
    │       ├── config.json                  # Proxy, mirrors, feeds & package preferences
    │       ├── catalog-cache.json           # Local catalog cache
    │       ├── autostage-history.json       # Auto-stage history
    │       ├── receipts/<id>.json           # Install receipts (with ownedFiles)
    │       ├── manifests/<id>.json          # Manifest snapshot of installed version
    │       └── feeds-cache/                 # Feeds, icons & README cache
    └── Staging/                             # Staged transaction queue
        ├── pending-updates.json             # Pending operations (gakuloader-staging/1)
        ├── last-apply-result.json           # Latest apply or rollback report
        ├── downloads/                       # Temporary archives during download
        ├── payloads/<txId>/                 # Verified & extracted files pending write
        └── backups/<txId>/                  # Temporary backups during execution (cleaned on success)
```

After launching the game, press **F1** to open the `GakuLoader` window and select **GakuMarket** from the pinned system-plugin section on the left. UI language and theme automatically follow `GakuLoader` settings.

---

## 2. Discovering Plugins

When opening the **Discover** tab, GakuMarket first loads the local `catalog-cache.json` to display the catalog, then merges the following sources as needed:

1. `official.json` and `curated.json` from `GakuLoader-Registry`
2. User-added **Custom HTTPS feeds**
3. `dist/tagged.json` snapshot from `GakuLoader-Registry`; falls back to live GitHub API scanning if the snapshot is missing, older than 48 hours, or when **Scan GitHub live** is clicked manually
4. Compatible projects and fork repositories indexed in `Mod-Directory`

### Search Filters
- **Search box**: Matches plugin name, ID, author, maintainer, tags, or `owner/repo`.
- **Filters**: Filter by source, channel (**All channels** / **Community** / **Third-party**), or tag.
- **Sorting**: Supports **Recently maintained**, **Recently added**, and **Name**.
- **Refresh catalog**: Reads prebuilt snapshots by default to reduce GitHub API rate-limit usage; click **Scan GitHub live** when you need to discover newly published repositories immediately.

### Card Badges

| Badge | Meaning |
|---|---|
| **Community** / **Third-party** | Distribution channel: community-maintained distribution or direct from the original author's repository |
| **Reviewed** / **Unreviewed** | Whether the entry has been reviewed in `GakuLoader-Registry`; inspect source code yourself before installing unreviewed items |
| **Unconfirmed** | Repository mentions `GakuLoader` but lacks a standard `gakuloader-plugin.json`; compatibility is unconfirmed |
| **No available Release** | Repository declares a manifest but has no downloadable archive yet; documentation can be viewed, install button is disabled |
| **Compatible** / **Conflict** / **Compatibility undeclared** | Computed from `compatibility.json`, host version, and manifests of installed plugins |
| **Withdrawn** | Listed in `withdrawn.json` as high-risk or migrated: blocks installation when not installed, and shows recommended replacement when installed |

### Plugin Details
After clicking a card to open the details dialog:
- **Documentation tabs**: Switch between **README**, **Release Notes**, and **Changelog**. Documentation is fetched asynchronously in the current UI language; closing the dialog or pressing `Esc` cancels pending network requests.
- **Release channels & version pinning**: Independently select `Stable` or `Pre-release` per plugin, pin a specific historical version, or keep **Follow latest in channel**.

### Install Plan
After clicking **Install**, **Update**, **Downgrade**, or **Replace**, the dialog previews the execution plan first:
- Automatically includes missing **required** dependencies and suggests **optional** recommended packages.
- Validates `minLoaderVersion`, known conflicts, and global file-ownership conflicts (whether target paths overlap with `ownedFiles[]` of other installed plugins).
- If files with the same name already exist on disk without an install receipt, an **Overwrite and install** confirmation is shown; download and SHA-256 verification begin only after confirmation.

---

## 3. Managing Installed Plugins

Switch to the **Installed** tab to manage `GakuLoader` itself, regular plugins, and companion components.

### Loader Core Card
The top section displays the current `gakuloader.core` version and revision, `GakuUpdater.exe` status (**Ready** or **Missing**), and toggles/buttons for **Auto** (background auto-staging for official and system plugins) and **Check & stage core update**.

### Plugin Management
- **Enable/disable toggle**: Calls host services directly to update the `[plugins]` section in `gakuloader.ini` and syncs the F1 panel state.
- **Locally installed (unmanaged)**: For DLLs placed manually into `plugins/`, GakuMarket matches online entries using repository metadata exported via `GakuPlugin_QueryMetadata` and PE version resources, offering **Adopt** or **Adopt and update** buttons.
- **Cross-source**: Installed plugins check for updates only from their original installation source. If a plugin with the same name has an update in another repository or feed, it will not overwrite automatically; click **Switch source and update** in the details dialog and confirm again.

### Safe Uninstall
After clicking **Uninstall** and confirming, GakuMarket only stages removal of the binary and UI asset files recorded in the receipt's `ownedFiles[]`. Personal configs and user data under `GakuLoader/Configs/<id>/`, `GakuLoader/PluginData/<id>/`, and `GakuLoader/UserData/<id>/` are preserved. If another installed plugin lists it as a required dependency, uninstallation is blocked with a prompt to uninstall the dependent plugin first.

### Applying Pending Updates

```mermaid
flowchart LR
    A[Click Install / Update / Uninstall] --> B[Download archive + SHA-256 verify + safe extract]
    B --> C[Write Staging/payloads and pending-updates.json]
    C --> D{Core or locked files involved?}
    D -->|Pure-plugin transaction| E[Auto-applied pre-load on next game launch]
    D -->|Includes gakuloader.core or needs core updater| F[Click Restart now to apply or enable Apply on exit]
    F --> G[After game exits, GakuUpdater.exe re-verifies SHA-256 and replaces or rolls back]
```

- **Pure-plugin changes**: Restarting the game automatically applies writes before plugin loading.
- **Core updates**: Require `GakuUpdater.exe` to be ready. Click **Restart now to apply** (warns that unsaved progress will be lost), or enable **Apply on exit** and exit the game normally.
- Before changes take effect, you can click **Cancel** in **Pending updates** to withdraw a staged transaction.

---

## 4. Marketplace Settings

### Search Result Filtering
Controls which categories appear on the **Discover** page: **Reviewed plugins**, **Unreviewed plugins**, **Potentially compatible projects** (enabled by default), and **Other mods** (disabled by default; when enabled, shows related tools in `Mod-Directory` that are not GakuLoader plugins).

### Network Configuration
- **Proxy mode**: Supports **System proxy** (default), **Direct (no proxy)**, **HTTP proxy**, and **SOCKS5 proxy**. When choosing HTTP or SOCKS5, enter the proxy host (e.g., `127.0.0.1`) and port (e.g., `7890`).
- **China mirrors**: When enabled, rewrites `raw.githubusercontent.com` requests to `cdn.jsdelivr.net/gh/...` and prepends a mirror prefix (default `https://gh-proxy.com/`) to `github.com` and `objects.githubusercontent.com` download URLs.
- **GitHub Personal Access Token (PAT)**: Increases GitHub API rate limits. Requests sent to any mirror strip the `Authorization` header, and every redirect hop re-validates the target domain so the token is sent only on direct connections to official GitHub hosts.

### Custom HTTPS Feeds
In the **Custom HTTPS feeds** section, enter a **Feed ID**, **Display name**, and `https://` URL to add a third-party catalog feed. Each feed can be toggled or removed individually.

---

## 5. Troubleshooting

1. **"Bridge service unavailable" when opening GakuMarket**
   - Cause: The host has not enabled WebView2 panels, or runtime components are missing.
   - Fix: Confirm the game was launched via `GakuLoader`, `WebView2Loader.dll` exists in the game root, WebView2 Evergreen Runtime is installed, and `gakuloader.ini` has `[host] ui=webview2`. Check `GakuLoader/Logs/gakuloader.log` for `[GakuMarket] Registered gaku.market.web-panel/v1`.
2. **Catalog refresh fails or snapshot is outdated**
   - Cause: Unable to reach GitHub directly, or anonymous requests hit the GitHub API rate limit (403/429).
   - Fix: Configure a system/local proxy or enable China mirrors in **Settings**; if you frequently use **Scan GitHub live**, add a read-only GitHub PAT.
3. **Core update cannot be applied and reports `GakuUpdater` missing**
   - Cause: `GakuLoader/tools/GakuUpdater.exe` does not exist.
   - Fix: Restore `GakuLoader/tools/GakuUpdater.exe` from the official `GakuLoader` release archive and retry the update.
4. **"File ownership conflict, cannot install" during installation**
   - Cause: Target files are already owned by another installed plugin's receipt or conflict with unmanaged local files.
   - Fix: Based on the conflicting file list in the error message, uninstall the plugin owning those files or manually remove the conflicting files before retrying.
5. **Confirming whether the previous update succeeded or rolled back**
   - Fix: Check `appliedCount`, `failedCount`, and `deferredCount` in `GakuLoader/Staging/last-apply-result.json` and `GakuLoader/Logs/gakuloader.log`.

[Docs Index](README.en.md) · [Project Home](../README.en.md)
