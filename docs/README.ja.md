[简体中文](README.md) | [English](README.en.md) | **日本語**

# GakuMarket ドキュメント一覧

*（開発者向け・互換仕様・セキュリティアーキテクチャの各ドキュメントは簡体字中国語でメンテナンスされています。）*

| ドキュメント | 対象読者 | 内容範囲 |
|---|---|---|
| [ユーザーガイド](USER_GUIDE.ja.md) | プレイヤー、制作者 | 導入手順、プラグイン検索、インストール済み管理、安全なアンインストール、ネットワーク設定、カスタムフィード、トラブルシューティング |
| [プラグイン互換ガイド](PLUGIN_COMPATIBILITY.md) | プラグイン開発者 | `gakuloader-plugin.json` 仕様、Release パッケージング、`SHA256SUMS.txt`、C ABI 連携、検出チャネル、審査フロー |
| [セキュリティアーキテクチャ](SECURITY_AND_ARCHITECTURE.md) | メンテナー、セキュリティ監査 | 階層アーキテクチャ、5段階信頼モデル、Origin Pinning、ファイル所有権保護、認証情報分離、ZIP 検証、2段階ステージング |
| [開発リファレンス](DEVELOPMENT_AND_RPC.md) | ソース貢献者、自動化スクリプト | リポジトリ構成、`build.ps1` ビルドスクリプト、オフラインプレビュー、`market.rpc` メソッド一覧 |

## 関連リポジトリ

- [GakuLoader ドキュメント](https://github.com/Gaku-Mod-Tools/GakuLoader/tree/main/docs)：ホスト設定、ディレクトリ規約（`ROOT_LAYOUT.md`、`PLUGIN_PATHS.md`）、プラグイン ABI（`PLUGIN_DEVELOPMENT.md`）
- [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry)：`official.json`、`curated.json`、`compatibility.json`、`withdrawn.json` およびローカル検証スクリプト
- [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools)：ゲーム外から `gaku_market_rpc` 経由で GakuMarket を呼び出すツール

[プロジェクトトップ](../README.ja.md)
