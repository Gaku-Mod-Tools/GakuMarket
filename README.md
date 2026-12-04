# GakuMarket

Official GakuLoader system plugin (`id: "gaku.market"`, `GAKU_PLUGIN_ROLE_SYSTEM`) providing:

- Multi-tier catalog aggregation (`official`, `curated`, `custom-feed`, `github-discovered`, `local-manual`) with strict Origin Pinning and withdrawn package alerts
- Hybrid discovery (`GakuLoader-Registry` snapshots with 48h staleness fallback + live GitHub topic scanning for `gakumas`, `gakumas-plugin`, `gakuloader-plugin`)
- WinHTTP proxy & China mirror routing (strictly stripping `Authorization` / GitHub PAT headers from mirror requests)
- HTTPS + release origin pinning + `SHA256SUMS.txt` / archive SHA-256 integrity verification (platform/maintainer account as trust root; SHA-256 verifies integrity rather than independent authenticity), plus safe ZIP extraction (path traversal, drive letter, UNC, symlink/reparse point, reserved device name, and allowlist enforcement)
- Dependency & conflict resolution, release channel & version pinning, Magpie-style auto-staging, atomic `gakuloader-staging/1` queues, and WebView2 React 19 UI (`gaku.market.web-panel/v1`)

## Build & Test

```powershell
# Build Release & Debug x64 DLLs, frontend UI, and run all native & frontend tests
.\build.ps1 -Target All -Configuration Both
```
