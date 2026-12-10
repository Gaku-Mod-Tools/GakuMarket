[简体中文](README.md) | **English** | [日本語](README.ja.md)

# GakuMarket Documentation Index

*(Developer, compatibility, and security specifications remain in Simplified Chinese.)*

| Document | Audience | Scope |
|---|---|---|
| [User Guide](USER_GUIDE.en.md) | Players, creators | Installation, Discover, Installed management, safe uninstall, network settings, custom feeds, troubleshooting |
| [Compatibility Guide](PLUGIN_COMPATIBILITY.md) | Plugin developers | `gakuloader-plugin.json` schema, Release packaging, `SHA256SUMS.txt`, C ABI integration, discovery channels, curation workflow |
| [Security Architecture](SECURITY_AND_ARCHITECTURE.md) | Maintainers, security reviewers | Layered architecture, five-tier trust model, Origin Pinning, file ownership guard, credential isolation, ZIP verification, two-phase staging |
| [Developer Reference](DEVELOPMENT_AND_RPC.md) | Contributors, automation scripts | Repository layout, `build.ps1`, offline UI preview, `market.rpc` method reference |

## Related Repositories

- [GakuLoader Docs](https://github.com/Gaku-Mod-Tools/GakuLoader/tree/main/docs): Host configuration, directory layout (`ROOT_LAYOUT.md`, `PLUGIN_PATHS.md`), and plugin ABI (`PLUGIN_DEVELOPMENT.md`)
- [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry): `official.json`, `curated.json`, `compatibility.json`, `withdrawn.json`, and local validation scripts
- [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools): Invoking GakuMarket externally via `gaku_market_rpc`

[Project Home](../README.en.md)
