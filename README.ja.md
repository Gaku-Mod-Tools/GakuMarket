<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/gakumarket-wordmark-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/gakumarket-wordmark-light.svg">
    <img src="assets/gakumarket-wordmark-light.svg" width="460" alt="GakuMarket: Plugin Marketplace and Atomic Updater for GakuLoader">
  </picture>
</p>

<p align="center"><b>GakuLoader 公式プラグインマーケットおよびアトミック自動更新管理プラグイン</b></p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-513BDF" alt="MIT license"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-513BDF" alt="Windows 10 and 11 x64">
  <img src="https://img.shields.io/badge/GakuLoader-%3E%3D1.2.0-513BDF" alt="GakuLoader >= 1.2.0">
  <img src="https://img.shields.io/badge/UI-WebView2%20React%2019-513BDF" alt="WebView2 React 19">
</p>

<p align="center"><a href="README.md">简体中文</a> | <a href="README.en.md">English</a> | <b>日本語</b></p>

**GakuMarket**（`id: "gaku.market"`、`GAKU_PLUGIN_ROLE_SYSTEM`）は [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) の公式システムプラグインです。PC（DMM 版）『学園アイドルマスター』内でプラグインの検索・インストール・更新・アンインストールおよび整合性検証を行います。

[ユーザーガイド](docs/USER_GUIDE.ja.md) · [プラグイン互換ガイド](docs/PLUGIN_COMPATIBILITY.md) · [セキュリティアーキテクチャ](docs/SECURITY_AND_ARCHITECTURE.md) · [開発リファレンス](docs/DEVELOPMENT_AND_RPC.md) · [ドキュメント一覧](docs/README.ja.md)

*（`docs/` 配下の開発者向け・セキュリティ仕様ドキュメントは簡体字中国語でメンテナンスされています。）*

---

## クイックスタート

### 動作要件
- Windows 10 / 11（64-bit x64）
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) `>= 1.2.0`（`version.dll`、`WebView2Loader.dll`、`GakuLoader/tools/GakuUpdater.exe`）
- Microsoft Edge WebView2 Evergreen Runtime（`GakuLoader/Configs/gakuloader.ini` の `[host] ui=webview2` が有効であること）

### ディレクトリ構成
`GakuMarket` は `GakuLoader` 公式リリースに同梱されています。手動導入する場合はゲームを完全終了し、`GakuMarket-*-win-x64.zip` を `GakuLoader/plugins/` に展開してください：

```text
<ゲームルート>/
├── gakumas.exe
├── version.dll
├── WebView2Loader.dll
└── GakuLoader/
    ├── Configs/gakuloader.ini
    ├── tools/GakuUpdater.exe
    ├── plugins/
    │   ├── GakuMarket.dll
    │   └── GakuMarket.UI/
    ├── PluginData/gaku.market/        # 設定、カタログキャッシュ、領収書 receipts/
    └── Staging/                       # 適用待ちキューと payloads/
```

### 基本操作
1. ゲーム起動後に **F1** で `GakuLoader` を開き、上部に固定表示されている **GakuMarket** を選択します。
2. **プラグイン検索** タブで検索・絞り込み・README や互換性の確認を行い、**インストール** から計画を確認してステージします。
3. **インストール済み** タブで有効/無効の切り替え、ローカル DLL の取り込み、アンインストール、**適用待ちキュー** の管理を行います。
   - プラグインのみの変更：次回ゲーム起動時に自動反映されます。
   - `GakuLoader` 本体を含む更新：**今すぐ再起動して適用**（または **終了時に自動適用** を有効にして通常終了）で `GakuUpdater.exe` が置換を行います。
4. **設定** タブでプロキシ、ミラー、GitHub PAT、検索結果の種類、**カスタム HTTPS フィード** を設定します。

---

## プラグイン開発者向け対応手順

1. **`gakuloader-plugin.json` の配置**：リポジトリルートと各 Release ZIP ルートの両方に `gakuloader-plugin/1` マニフェストを配置します（Localify RE の `plugin.json` とは別ファイル名です）。
2. **GitHub Releases と整合性ファイル**：SemVer タグ（例：`v1.0.0`）でリリースし、DLL や `*.UI/` を ZIP ルート（または `plugins/` 配下）に格納します。パストラバーサル、Windows 予約デバイス名、保護対象コアファイルを含めず、`SHA256SUMS.txt` を添付してください。
3. **ネイティブメタデータ連携（推奨）**：`GakuPlugin_QueryMetadata`（[GakuPluginMetadata.h](include/GakuPluginMetadata.h)）をエクスポートすると手動導入済み DLL もリポジトリと照合でき、`GakuPaths`（[GakuPaths.h](include/GakuPaths.h)）を使うことでユーザーデータを保護できます。
4. **自動検出または審査レジストリ登録**：GitHub トピック `gakuloader-plugin`（または `gakumas-plugin` / `gakumas`）を付与すると自動検出対象になります。審査済みステータスを得るには [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry) の `curated.json` へ PR を提出してください。

最小構成の `gakuloader-plugin.json`：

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

## ソースビルド

要件：Windows 10 / 11 x64、Visual Studio 2022（`v143`）または 2026（`v145`）C++ デスクトップ開発ワークロードと Windows SDK、Node.js。

```powershell
# Release & Debug x64 DLL、フロントエンド UI のビルドと全テスト実行
.\build.ps1 -Target All -Configuration Both

# ドキュメント・マニフェスト・リンク整合性チェック
.\tools\test-docs.ps1
```

---

## ライセンス

[MIT License](LICENSE) の下で公開されています。サードパーティ表記は [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) を参照してください。
