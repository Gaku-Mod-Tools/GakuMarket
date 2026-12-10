**简体中文** | [English](README.en.md) | [日本語](README.ja.md)

# GakuMarket 文档索引

| 文档 | 适用对象 | 内容范围 |
|---|---|---|
| [使用指南](USER_GUIDE.md) | 玩家、创作者 | 安装部署、发现插件、已安装管理、安全卸载、网络设置、自定义订阅源、常见问题排查 |
| [插件兼容指南](PLUGIN_COMPATIBILITY.md) | 插件开发者 | `gakuloader-plugin.json` 规范、Release 打包、`SHA256SUMS.txt`、C ABI 协同、发现渠道与收录流程 |
| [安全架构](SECURITY_AND_ARCHITECTURE.md) | 维护者、安全审查 | 分层架构、五级可信体系、Origin Pinning、文件所有权防护、凭据隔离、ZIP 校验、双阶段落盘 |
| [开发参考](DEVELOPMENT_AND_RPC.md) | 源码贡献者、自动化脚本 | 仓库结构、`build.ps1` 构建脚本、离线预览、`market.rpc` 接口清单 |

## 关联仓库

- [GakuLoader 文档](https://github.com/Gaku-Mod-Tools/GakuLoader/tree/main/docs)：宿主配置、目录约定（`ROOT_LAYOUT.md`、`PLUGIN_PATHS.md`）与插件 ABI（`PLUGIN_DEVELOPMENT.md`）
- [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry)：`official.json`、`curated.json`、`compatibility.json`、`withdrawn.json` 与本地校验脚本
- [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools)：在游戏外通过 `gaku_market_rpc` 调用 GakuMarket

[返回项目首页](../README.md)
