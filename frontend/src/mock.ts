import { BridgeError } from './bridge/protocol'
import { comparePackageVersion, findLocalMatchForCatalogEntry, getReleasePreferences, selectCandidateRelease } from './lib/catalogUtils'
import type {
  CatalogEntry,
  InstallPlan,
  MarketBridgeClient,
  MarketEventName,
  MarketEvents,
  MarketMethodName,
  MarketMethods,
  MarketSnapshot,
  ReleaseChannel,
  UiLanguage,
} from './protocol'

function clone<T>(v: T): T {
  return JSON.parse(JSON.stringify(v)) as T
}

function resolvePreviewThemeFromUrl(): number {
  if (typeof window === 'undefined') return 0
  const param = new URLSearchParams(window.location.search).get('theme')?.toLowerCase()
  switch (param) {
    case 'sapphire': return 1
    case 'paper': return 2
    case 'apple-light': return 3
    case 'apple-dark': return 4
    default: return 0
  }
}

const MOCK_LOADER_LIGHT_SVG =
  'data:image/svg+xml;utf8,' +
  encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect x="8" y="8" width="48" height="48" rx="10" fill="none" stroke="#2563eb" stroke-width="5"/><path d="M22 32l7 7 13-14" fill="none" stroke="#2563eb" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/></svg>',
  )
const MOCK_LOADER_DARK_SVG =
  'data:image/svg+xml;utf8,' +
  encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect x="8" y="8" width="48" height="48" rx="10" fill="none" stroke="#60a5fa" stroke-width="5"/><path d="M22 32l7 7 13-14" fill="none" stroke="#60a5fa" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/></svg>',
  )
const MOCK_MOTION_LIGHT_SVG =
  'data:image/svg+xml;utf8,' +
  encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><circle cx="24" cy="32" r="12" fill="none" stroke="#1e2023" stroke-width="5"/><path d="M36 44l10-24 10 24" fill="none" stroke="#dc2626" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/></svg>',
  )
const MOCK_MOTION_DARK_SVG =
  'data:image/svg+xml;utf8,' +
  encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><circle cx="24" cy="32" r="12" fill="none" stroke="#e5e7eb" stroke-width="5"/><path d="M36 44l10-24 10 24" fill="none" stroke="#f87171" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/></svg>',
  )

export class MockMarketBridgeClient implements MarketBridgeClient {
  readonly kind = 'mock' as const
  private readonly handlers = new Map<MarketEventName, Set<(payload: never) => void>>()
  private snapshot: MarketSnapshot
  private detailDelayMs = 0
  private detailTimers = new Map<string, ReturnType<typeof setTimeout>>()
  private fetchedLangsByEntry = new Map<string, Set<string>>()
  public cancelledDetailRequests: string[] = []
  public requestedDetailLangs: string[] = []

  setDetailDelayMs(ms: number): void {
    this.detailDelayMs = ms
  }

  constructor(initial?: Partial<MarketSnapshot>) {
    const catalog: CatalogEntry[] = [
      {
        id: 'gakuloader.core',
        entryKey: 'gakuloader.core#gaku-mod-tools/gakuloader',
        repoFullName: 'Gaku-Mod-Tools/GakuLoader',
        defaultBranch: 'main',
        kind: 'loader',
        systemPlugin: true,
        name: 'GakuLoader',
        localizedNames: {},
        summary: 'Native plugin host, WebView2 shell, and atomic self-updater.',
        localizedSummaries: {
          'zh-CN': '原生插件宿主、WebView2 管理面板与原子自更新器。',
          ja: 'ネイティブプラグインホストとアトミック自動更新。',
        },
        icon: 'assets/gakuloader-light.svg',
        iconDark: 'assets/gakuloader-dark.svg',
        iconUrl: MOCK_LOADER_LIGHT_SVG,
        iconDarkUrl: MOCK_LOADER_DARK_SVG,
        authors: ['crested-ezios'],
        maintainers: [],
        license: 'GPL-3.0-only',
        categories: ['core'],
        tags: ['loader', 'core'],
        repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuLoader',
        issuesUrl: 'https://github.com/Gaku-Mod-Tools/GakuLoader/issues',
        homepageUrl: 'https://github.com/Gaku-Mod-Tools/GakuLoader',
        minLoaderVersion: '',
        entryDll: '',
        auxiliaryDlls: [],
        dependencies: [],
        conflicts: [],
        primaryTier: 'official',
        primaryFeedId: 'official',
        primarySourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json',
        distributionChannel: 'community',
        reviewStatus: 'reviewed',
        hasRelease: true,
        unreviewed: false,
        owner: {
          login: 'Gaku-Mod-Tools',
          displayName: 'GakuModTools',
          profileUrl: 'https://github.com/Gaku-Mod-Tools',
        },
        stars: 120,
        addedAtUtc: '2026-11-01T00:00:00Z',
        pushedAtUtc: '2026-12-01T10:00:00Z',
        latestReleaseAtUtc: '2026-12-01T10:00:00Z',
        effectiveUpdatedAtUtc: '2026-12-01T10:00:00Z',
        withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
        compatibility: {
          source: 'registry',
          status: 'compatible',
          abiVersion: 1,
          conflicts: [],
          note: 'Verified compatible with ABI v1 plugins.',
          localizedNotes: {
            'zh-CN': '已通过社区兼容性表核验，与当前 ABI v1 插件兼容。',
            'zh-TW': '已通過社群相容性表核驗，與目前 ABI v1 外掛相容。',
            en: 'Verified compatible by the Registry compatibility matrix.',
            ja: 'レジストリ互換性表で互換性を確認済みです。',
          },
        },
        allSources: [
          {
            tier: 'official',
            feedId: 'official',
            feedName: 'Official Registry',
            sourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json',
            repoFullName: 'Gaku-Mod-Tools/GakuLoader',
            hasRelease: true,
            releases: [
              {
                version: '1.3.0',
                prerelease: false,
                publishedAtUtc: '2026-12-01T10:00:00Z',
                downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuLoader/releases/download/v1.3.0/GakuLoader-v1.3.0-win-x64.zip',
                assetName: 'GakuLoader-v1.3.0-win-x64.zip',
                sha256: 'abc123',
                releaseNotes: 'Added Plugin Marketplace host API and atomic updater.',
                sizeBytes: 3420120,
              },
            ],
          },
        ],
        releases: [
          {
            version: '1.3.0',
            releaseTag: 'v1.3.0',
            prerelease: false,
            publishedAtUtc: '2026-12-01T10:00:00Z',
            downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuLoader/releases/download/v1.3.0/GakuLoader-v1.3.0-win-x64.zip',
            assetName: 'GakuLoader-v1.3.0-win-x64.zip',
            sha256: 'abc123',
            releaseNotes:
              '### Loader v1.3.0\n\n- Added `gakuloader.plugin-management/v1` host API\n- Added **Ed25519** signature verification in `GakuUpdater.exe`\n\nSee [release guide](https://github.com/Gaku-Mod-Tools/GakuLoader/releases/tag/v1.3.0).',
            sizeBytes: 3420120,
          },
        ],
        readmeByLang: {
          'zh-CN':
            '# GakuLoader\n\n提供原生插件加载、WebView2 面板宿主与退出期原子更新。\n\n## 核心特性\n\n- 统一 WebView2 主题与字体注入\n- 退出期原子更新与回滚保护\n\n| 组件 | 作用 |\n|---|---|\n| `version.dll` | 宿主入口 |\n| `GakuUpdater.exe` | 退出期更新器 |\n\n```json\n{\n  "pluginAbiVersion": 1\n}\n```\n\n详情见 [GitHub 仓库](https://github.com/Gaku-Mod-Tools/GakuLoader)。',
          en: '# GakuLoader\n\nNative plugin host and atomic self-updater.\n\n- Unified WebView2 theme & font injection\n- Atomic exit-time updates\n\nSee [GitHub](https://github.com/Gaku-Mod-Tools/GakuLoader).',
          ja: '# GakuLoader\n\nネイティブプラグインホストと自動更新機構。\n\n- WebView2 テーマ同期\n- 終了時のアトミック更新\n\n詳細は [GitHub](https://github.com/Gaku-Mod-Tools/GakuLoader) を参照してください。',
          default: '# GakuLoader\n\n提供原生插件加载、WebView2 面板宿主与退出期原子更新。',
        },
        changelog: '## v1.3.0\n- Added `gakuloader.plugin-management/v1`\n- Added `GakuUpdater.exe`',
      },
      {
        id: 'gaku.motion',
        entryKey: 'gaku.motion#gaku-mod-tools/gakumotion',
        repoFullName: 'Gaku-Mod-Tools/GakuMotion',
        defaultBranch: 'main',
        kind: 'plugin',
        systemPlugin: false,
        name: 'GakuMotion',
        localizedNames: { 'zh-CN': 'GakuMotion 动作控制', en: 'GakuMotion', ja: 'GakuMotion' },
        summary: 'Custom animation, facial and dance control for Gakumas.',
        localizedSummaries: {
          'zh-CN': '面向学园偶像大师的动作、表情与舞蹈控制插件。',
          ja: '学マス向けモーション・表情・ダンス制御プラグイン。',
        },
        icon: 'assets/branding/gakumotion-icon-light.svg',
        iconDark: 'assets/branding/gakumotion-icon-dark.svg',
        iconUrl: MOCK_MOTION_LIGHT_SVG,
        iconDarkUrl: MOCK_MOTION_DARK_SVG,
        authors: ['crested-ezios'],
        maintainers: ['crested-ezios'],
        license: 'MIT',
        categories: ['animation', 'camera'],
        tags: ['dance', 'vmd', 'pose'],
        repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
        issuesUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion/issues',
        homepageUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
        minLoaderVersion: '>=1.2.0',
        entryDll: 'GakuMotion.dll',
        auxiliaryDlls: ['GakuMotion.VmdImporter.Native.dll'],
        dependencies: [{ id: 'gaku.burst-bridge', versionRange: '>=0.4.0', kind: 'optional' }],
        conflicts: [],
        primaryTier: 'curated',
        primaryFeedId: 'curated',
        primarySourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
        distributionChannel: 'author',
        reviewStatus: 'reviewed',
        hasRelease: true,
        unreviewed: false,
        owner: {
          login: 'crested-ezios',
          displayName: 'crested-ezios',
          profileUrl: 'https://github.com/crested-ezios',
        },
        stars: 85,
        addedAtUtc: '2026-11-10T00:00:00Z',
        pushedAtUtc: '2026-11-29T08:00:00Z',
        latestReleaseAtUtc: '2026-11-28T08:00:00Z',
        effectiveUpdatedAtUtc: '2026-11-29T08:00:00Z',
        withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
        compatibility: {
          source: 'manifest',
          minLoaderVersion: '>=1.2.0',
          abiVersion: 1,
          conflicts: [],
        },
        allSources: [
          {
            tier: 'curated',
            feedId: 'curated',
            feedName: 'Curated Registry',
            sourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
            repoFullName: 'Gaku-Mod-Tools/GakuMotion',
            hasRelease: true,
            releases: [
              {
                version: '0.8.0',
                prerelease: false,
                publishedAtUtc: '2026-11-28T08:00:00Z',
                downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v0.8.0/GakuMotion-v0.8.0-win-x64.zip',
                assetName: 'GakuMotion-v0.8.0-win-x64.zip',
                sha256: 'def456',
                releaseNotes: 'Improved facial expression blending.',
                sizeBytes: 1850200,
              },
              {
                version: '0.9.0-beta.1',
                prerelease: true,
                publishedAtUtc: '2026-12-01T08:00:00Z',
                downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v0.9.0-beta.1/GakuMotion-v0.9.0-beta.1-win-x64.zip',
                assetName: 'GakuMotion-v0.9.0-beta.1-win-x64.zip',
                sha256: 'def789',
                releaseNotes: 'Experimental multi-idol physics sync.',
                sizeBytes: 1900100,
              },
            ],
          },
          {
            tier: 'github-discovered',
            feedId: 'github-snapshot',
            feedName: 'GitHub Topic Snapshot',
            sourceUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
            repoFullName: 'Gaku-Mod-Tools/GakuMotion',
            hasRelease: true,
            releases: [],
          },
        ],
        releases: [
          {
            version: '0.8.0',
            releaseTag: 'v0.8.0',
            prerelease: false,
            publishedAtUtc: '2026-11-28T08:00:00Z',
            downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v0.8.0/GakuMotion-v0.8.0-win-x64.zip',
            assetName: 'GakuMotion-v0.8.0-win-x64.zip',
            sha256: 'def456',
            releaseNotes:
              '### v0.8.0 变更内容\n\n- 优化表情混合权重曲线\n- 修复三人舞蹈室通道同步延迟\n\n| 模块 | 状态 |\n|---|---|\n| Facial | 已稳定 |\n| DanceRoom | 已修复 |\n\n查看 [发布说明](https://github.com/Gaku-Mod-Tools/GakuMotion/releases/tag/v0.8.0)。',
            sizeBytes: 1850200,
          },
          {
            version: '0.9.0-beta.1',
            releaseTag: 'v0.9.0-beta.1',
            prerelease: true,
            publishedAtUtc: '2026-12-01T08:00:00Z',
            downloadUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v0.9.0-beta.1/GakuMotion-v0.9.0-beta.1-win-x64.zip',
            assetName: 'GakuMotion-v0.9.0-beta.1-win-x64.zip',
            sha256: 'def789',
            releaseNotes:
              '### v0.9.0-beta.1 预发布\n\n- 实验性多偶像物理同步桥接\n- 新增 `control/v1` 阵型偏移接口\n\n> 需配合 `GakuBurstBridge >= 0.4.0` 使用。',
            sizeBytes: 1900100,
          },
        ],
        readmeByLang: {
          'zh-CN':
            '# GakuMotion\n\n支持 VMD 舞蹈导入、表情面板与多偶像舞台控制。\n\n## 功能概览\n\n- [x] VMD 动作与相机导入\n- [x] 3 人阵型编排\n- [ ] 实时物理参数预设\n\n| 功能 | 最低宿主 |\n|---|---|\n| 基础动作 | `>=1.2.0` |\n| 物理伴生 | `GakuBurstBridge` |\n\n```powershell\n# 检查桥接状态\ngaku_status\n```\n\n更多信息访问 [GakuMotion 仓库](https://github.com/Gaku-Mod-Tools/GakuMotion)。',
          en:
            '# GakuMotion\n\nVMD animation, facial control, and multi-idol choreography.\n\n## Features\n\n- [x] VMD motion & camera import\n- [x] Multi-idol formation\n\n| Feature | Requirement |\n|---|---|\n| Core motion | `>=1.2.0` |\n\nSee [repository](https://github.com/Gaku-Mod-Tools/GakuMotion).',
        },
        changelog: '## v0.8.0\n- Facial channel diagnostics\n- Better dance room compatibility',
      },
      {
        id: 'community.wip-pose',
        entryKey: 'community.wip-pose#community-dev/wip-pose-helper',
        repoFullName: 'community-dev/wip-pose-helper',
        defaultBranch: 'main',
        kind: 'plugin',
        systemPlugin: false,
        name: 'Community WIP Pose Helper',
        localizedNames: { 'zh-CN': '社区实验姿势助手' },
        summary: 'Discovered via gakuloader-plugin topic; awaiting first release.',
        localizedSummaries: { 'zh-CN': '通过 GitHub Topic 自动发现，仓库尚无正式 Release 资产。' },
        version: '0.1.0+gaku1',
        authors: ['community-dev'],
        maintainers: [],
        license: 'MIT',
        categories: ['utility'],
        tags: ['gakuloader-plugin', 'pose'],
        repositoryUrl: 'https://github.com/community-dev/wip-pose-helper',
        issuesUrl: '',
        homepageUrl: '',
        minLoaderVersion: '>=1.2.0',
        entryDll: 'WipPose.dll',
        auxiliaryDlls: [],
        dependencies: [],
        conflicts: [],
        primaryTier: 'github-discovered',
        primaryFeedId: 'github-live',
        primarySourceUrl: 'https://github.com/community-dev/wip-pose-helper',
        distributionChannel: 'author',
        reviewStatus: 'unreviewed',
        hasRelease: false,
        unreviewed: true,
        owner: {
          login: 'community-dev',
          profileUrl: 'https://github.com/community-dev',
        },
        stars: 12,
        addedAtUtc: '2026-12-01T06:00:00Z',
        pushedAtUtc: '2026-12-01T05:00:00Z',
        effectiveUpdatedAtUtc: '2026-12-01T05:00:00Z',
        withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
        compatibility: {
          source: 'registry',
          status: 'compatible',
          abiVersion: 1,
          conflicts: [],
          note: 'Verified compatible with ABI v1 plugins.',
          localizedNotes: {
            'zh-CN': '已通过社区兼容性表核验，与当前 ABI v1 插件兼容。',
            'zh-TW': '已通過社群相容性表核驗，與目前 ABI v1 外掛相容。',
            en: 'Verified compatible by the Registry compatibility matrix.',
            ja: 'レジストリ互換性表で互換性を確認済みです。',
          },
        },
        allSources: [
          {
            tier: 'github-discovered',
            feedId: 'github-live',
            feedName: 'GitHub Live Discovery',
            sourceUrl: 'https://github.com/community-dev/wip-pose-helper',
            repoFullName: 'community-dev/wip-pose-helper',
            hasRelease: false,
            releases: [],
          },
        ],
        releases: [],
      },
      {
        id: 'legacy.unsafe-cam',
        entryKey: 'legacy.unsafe-cam#legacy/unsafe-cam',
        repoFullName: 'legacy/unsafe-cam',
        defaultBranch: 'main',
        kind: 'plugin',
        systemPlugin: false,
        name: 'Legacy Unsafe Camera',
        localizedNames: { 'zh-CN': '旧版相机插件' },
        summary: 'Deprecated camera hook plugin.',
        localizedSummaries: { 'zh-CN': '存在相机 Hook 冲突的旧版相机插件。' },
        authors: ['legacy-author'],
        maintainers: [],
        license: 'MIT',
        categories: ['camera'],
        tags: ['camera'],
        repositoryUrl: 'https://github.com/legacy/unsafe-cam',
        issuesUrl: '',
        homepageUrl: '',
        minLoaderVersion: '>=1.0.0',
        entryDll: 'LegacyCam.dll',
        auxiliaryDlls: [],
        dependencies: [],
        conflicts: [],
        primaryTier: 'curated',
        primaryFeedId: 'curated',
        primarySourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
        distributionChannel: 'author',
        reviewStatus: 'reviewed',
        hasRelease: true,
        unreviewed: false,
        addedAtUtc: '2026-10-01T00:00:00Z',
        latestReleaseAtUtc: '2026-10-01T00:00:00Z',
        effectiveUpdatedAtUtc: '2026-10-01T00:00:00Z',
        withdrawn: {
          withdrawn: false,
          reason: '',
          replacementId: '',
          severity: 'high',
        },
        compatibility: {
          source: 'registry',
          status: 'conflict',
          minLoaderVersion: '>=1.0.0',
          abiVersion: 1,
          conflicts: [
            {
              id: 'gakuloader.core',
              versionRange: '*',
              reason: 'Conflicts with GakuLoader Camera Authority',
            },
          ],
          note: 'Conflicts with GakuLoader Camera Authority.',
          localizedNotes: {
            'zh-CN': '与 GakuLoader Camera Authority 存在已知冲突。',
            'zh-TW': '與 GakuLoader Camera Authority 存在已知衝突。',
            en: 'Known conflict with GakuLoader Camera Authority.',
            ja: 'GakuLoader Camera Authority との既知の競合があります。',
          },
        },
        allSources: [],
        releases: [
          {
            version: '0.2.0',
            prerelease: false,
            publishedAtUtc: '2026-10-01T00:00:00Z',
            downloadUrl: 'https://example.com/legacy.zip',
            assetName: 'LegacyCam.zip',
            sha256: '0000',
            releaseNotes: '',
            sizeBytes: 50000,
          },
        ],
      },
      {
        id: 'gaku.burst-bridge',
        entryKey: 'gaku.burst-bridge#crested-ezios/gakuburstbridge',
        repoFullName: 'crested-ezios/GakuBurstBridge',
        defaultBranch: 'main',
        kind: 'component',
        systemPlugin: false,
        name: 'GakuBurstBridge',
        localizedNames: {
          'zh-CN': 'GakuBurstBridge 物理伴生库',
          'zh-TW': 'GakuBurstBridge 物理伴生庫',
          en: 'GakuBurstBridge',
          ja: 'GakuBurstBridge',
        },
        summary: 'Optional Windows x64 native Burst Swing physics companion library loaded on demand by GakuMotion.',
        localizedSummaries: {
          'zh-CN': '由 GakuMotion 按需加载的可选 Windows x64 原生 Burst Swing 物理伴生库。',
          'zh-TW': '由 GakuMotion 按需載入的可選 Windows x64 原生 Burst Swing 物理伴生庫。',
          ja: 'GakuMotion がオンデマンドで読み込むオプションの Windows x64 ネイティブ Burst Swing 物理コンパニオンライブラリ。',
        },
        authors: ['crested-ezios'],
        maintainers: ['crested-ezios'],
        license: 'MIT',
        categories: ['physics', 'companion'],
        tags: ['physics', 'burst-swing', 'companion-dll'],
        repositoryUrl: 'https://github.com/crested-ezios/GakuBurstBridge',
        issuesUrl: 'https://github.com/crested-ezios/GakuBurstBridge/issues',
        homepageUrl: 'https://github.com/crested-ezios/GakuBurstBridge',
        minLoaderVersion: '>=1.1.0',
        entryDll: 'GakuBurstBridge.dll',
        auxiliaryDlls: [],
        dependencies: [{ id: 'gaku.motion', versionRange: '>=0.1.0', kind: 'optional' }],
        conflicts: [],
        primaryTier: 'curated',
        primaryFeedId: 'curated',
        primarySourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
        distributionChannel: 'author',
        reviewStatus: 'reviewed',
        hasRelease: true,
        unreviewed: false,
        owner: {
          login: 'crested-ezios',
          displayName: 'crested-ezios',
          profileUrl: 'https://github.com/crested-ezios',
        },
        stars: 32,
        addedAtUtc: '2026-11-15T00:00:00Z',
        pushedAtUtc: '2026-11-27T08:00:00Z',
        latestReleaseAtUtc: '2026-11-27T08:00:00Z',
        effectiveUpdatedAtUtc: '2026-11-27T08:00:00Z',
        withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
        compatibility: {
          source: 'manifest',
          minLoaderVersion: '>=1.1.0',
          abiVersion: 1,
          conflicts: [],
        },
        allSources: [
          {
            tier: 'curated',
            feedId: 'curated',
            feedName: 'Curated Registry',
            sourceUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
            repoFullName: 'crested-ezios/GakuBurstBridge',
            hasRelease: true,
            releases: [
              {
                version: '0.2.0',
                revision: 1,
                releaseTag: 'v0.2.0-r1',
                prerelease: false,
                publishedAtUtc: '2026-11-27T08:00:00Z',
                downloadUrl: 'https://github.com/crested-ezios/GakuBurstBridge/releases/download/v0.2.0-r1/GakuBurstBridge-0.2.0-win-x64.zip',
                assetName: 'GakuBurstBridge-0.2.0-win-x64.zip',
                sha256: 'bb2200',
                releaseNotes: 'Rebuilt Burst Swing companion library.',
                sizeBytes: 980100,
              },
            ],
          },
        ],
        releases: [
          {
            version: '0.2.0',
            revision: 1,
            releaseTag: 'v0.2.0-r1',
            prerelease: false,
            publishedAtUtc: '2026-11-27T08:00:00Z',
            downloadUrl: 'https://github.com/crested-ezios/GakuBurstBridge/releases/download/v0.2.0-r1/GakuBurstBridge-0.2.0-win-x64.zip',
            assetName: 'GakuBurstBridge-0.2.0-win-x64.zip',
            sha256: 'bb2200',
            releaseNotes:
              '### v0.2.0-r1\n\n- 重建 `GakuBurstBridge.dll` 导出符号\n- 修复布料碰撞体重置边界',
            sizeBytes: 980100,
          },
        ],
      },
      {
        id: 'moddir.camera-preset',
        entryKey: 'moddir.camera-preset#sample-user/gakumas-camera-presets',
        repoFullName: 'sample-user/gakumas-camera-presets',
        defaultBranch: 'main',
        kind: 'plugin',
        systemPlugin: false,
        name: 'Camera Preset Pack',
        localizedNames: {
          'zh-CN': '摄影相机预设补充包',
          'zh-TW': '攝影相機預設補充包',
          en: 'Camera Preset Pack',
          ja: 'カメラプリセット集',
        },
        summary: 'Supplemental entry discovered from Mod-Directory without a full compatibility manifest.',
        localizedSummaries: {
          'zh-CN': '来自 Mod-Directory 补充目录的未审核条目，缺少完整兼容清单。',
          'zh-TW': '來自 Mod-Directory 補充目錄的未審核條目，缺少完整相容清單。',
          ja: 'Mod-Directory 補足カタログ由来の未審査エントリ（互換性マニフェスト未記載）。',
        },
        version: '0.3.0',
        authors: ['sample-user'],
        maintainers: [],
        license: 'MIT',
        categories: ['camera'],
        tags: ['mod-directory', 'camera'],
        repositoryUrl: 'https://github.com/sample-user/gakumas-camera-presets',
        issuesUrl: '',
        homepageUrl: '',
        minLoaderVersion: '',
        entryDll: 'CameraPresetPack.dll',
        auxiliaryDlls: [],
        dependencies: [],
        conflicts: [],
        primaryTier: 'github-discovered',
        primaryFeedId: 'mod-directory',
        primarySourceUrl: 'https://github.com/sample-user/gakumas-camera-presets',
        distributionChannel: 'author',
        reviewStatus: 'unreviewed',
        hasRelease: true,
        unreviewed: true,
        resultCategory: 'potential-compatible',
        unconfirmedCompatibility: true,
        owner: {
          login: 'sample-user',
          profileUrl: 'https://github.com/sample-user',
        },
        stars: 19,
        addedAtUtc: '2026-11-18T00:00:00Z',
        pushedAtUtc: '2026-11-26T08:00:00Z',
        latestReleaseAtUtc: '2026-11-26T08:00:00Z',
        effectiveUpdatedAtUtc: '2026-11-26T08:00:00Z',
        withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
        compatibility: {
          source: 'manifest',
          conflicts: [],
          note: 'Indexed from Mod-Directory; repository has no formal compatibility declaration.',
          localizedNotes: {
            'zh-CN': '收录自 Mod-Directory 补充目录，未声明兼容范围（不保证兼容）。',
            'zh-TW': '收錄自 Mod-Directory 補充目錄，未聲明相容範圍（不保證相容）。',
            en: 'Indexed from Mod-Directory; compatibility range not declared (compatibility not guaranteed).',
            ja: 'Mod-Directory 補足カタログから収録。互換範囲が未宣言です（互換性は保証されません）。',
          },
        },
        allSources: [
          {
            tier: 'github-discovered',
            feedId: 'mod-directory',
            feedName: 'Mod-Directory Supplement',
            sourceUrl: 'https://github.com/sample-user/gakumas-camera-presets',
            repoFullName: 'sample-user/gakumas-camera-presets',
            hasRelease: true,
            releases: [
              {
                version: '0.3.0',
                releaseTag: 'v0.3.0',
                prerelease: false,
                publishedAtUtc: '2026-11-26T08:00:00Z',
                downloadUrl: 'https://github.com/sample-user/gakumas-camera-presets/releases/download/v0.3.0/CameraPresetPack.zip',
                assetName: 'CameraPresetPack.zip',
                sha256: 'cc3300',
                releaseNotes: '### v0.3.0\n\n- Added 4 portrait camera presets',
                sizeBytes: 120000,
              },
            ],
          },
        ],
        releases: [
          {
            version: '0.3.0',
            releaseTag: 'v0.3.0',
            prerelease: false,
            publishedAtUtc: '2026-11-26T08:00:00Z',
            downloadUrl: 'https://github.com/sample-user/gakumas-camera-presets/releases/download/v0.3.0/CameraPresetPack.zip',
            assetName: 'CameraPresetPack.zip',
            sha256: 'cc3300',
            releaseNotes: '### v0.3.0\n\n- Added 4 portrait camera presets',
            sizeBytes: 120000,
          },
        ],
      },
    ]

    for (const entry of catalog) {
      const primary = entry.allSources.find((source) => source.feedId === entry.primaryFeedId)
      if (primary) primary.releases = entry.releases
    }

    this.snapshot = {
      host: {
        loaderVersion: '1.2.0',
        pluginAbiVersion: 1,
        updaterPresent: true,
        pendingUpdateCount: 0,
        updaterArmedOnExit: false,
        gameRoot: 'F:\\Games\\gakumas',
        localRoot: 'F:\\Games\\gakumas\\GakuLoader',
        pluginsRoot: 'F:\\Games\\gakumas\\GakuLoader\\plugins',
        stagingRoot: 'F:\\Games\\gakumas\\GakuLoader\\Staging',
        updaterPath: 'F:\\Games\\gakumas\\GakuLoader\\tools\\GakuUpdater.exe',
      },
      settings: {
        language: 'zh-CN',
        proxyMode: 'system',
        proxyHost: '',
        proxyPort: 7890,
        chinaMirrorEnabled: false,
        mirrorPrefix: 'https://gh-proxy.com/',
        hasGithubPat: false,
        autoStageOfficial: true,
        includeGithubDiscovered: true,
        resultTypes: {
          reviewed: true,
          unreviewedPlugin: true,
          potentialCompatible: true,
          otherMod: false,
        },
        defaultChannel: 'stable',
        snapshotMaxAgeHours: 48,
      },
      customFeeds: [
        {
          id: 'team.mirror',
          name: 'Team Community Feed',
          url: 'https://example.com/gakumas/feed.json',
          enabled: true,
          expectedSha256: '',
          lastFetchedUtc: '2026-12-01T12:00:00Z',
          lastError: '',
        },
      ],
      packagePrefs: {},
      catalog,
      receipts: {
        'gaku.market': {
          schema: 'gakuloader-receipt/1',
          packageId: 'gaku.market',
          kind: 'system-plugin',
          version: '1.0.0',
          originTier: 'official',
          originFeedId: 'official',
          originUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json',
          repoFullName: 'Gaku-Mod-Tools/GakuMarket',
          repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuMarket',
          channel: 'stable',
          pinnedVersion: '',
          installedAtUtc: '2026-12-01T09:00:00Z',
          sha256: 'deadbeef',
          entryDll: 'GakuMarket.dll',
          auxiliaryDlls: [],
          ownedFiles: ['plugins/GakuMarket.dll'],
          autoStaged: false,
        },
        'gaku.motion': {
          schema: 'gakuloader-receipt/1',
          packageId: 'gaku.motion',
          kind: 'plugin',
          version: '0.7.0',
          originTier: 'github-discovered',
          originFeedId: 'github-live',
          originUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
          repoFullName: 'Gaku-Mod-Tools/GakuMotion',
          repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
          channel: 'stable',
          pinnedVersion: '',
          installedAtUtc: '2026-11-20T09:00:00Z',
          sha256: 'cafebabe',
          entryDll: 'GakuMotion.dll',
          auxiliaryDlls: [],
          ownedFiles: ['plugins/GakuMotion.dll'],
          autoStaged: false,
        },
        'gaku.burst-bridge': {
          schema: 'gakuloader-receipt/1',
          packageId: 'gaku.burst-bridge',
          kind: 'component',
          version: '0.2.0',
          revision: 0,
          releaseTag: 'v0.2.0',
          originTier: 'curated',
          originFeedId: 'curated',
          originUrl: 'https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json',
          repoFullName: 'crested-ezios/GakuBurstBridge',
          repositoryUrl: 'https://github.com/crested-ezios/GakuBurstBridge',
          channel: 'stable',
          pinnedVersion: '',
          installedAtUtc: '2026-11-22T09:00:00Z',
          sha256: 'bb1100',
          assetName: 'GakuBurstBridge-0.2.0-win-x64.zip',
          entryDll: 'GakuBurstBridge.dll',
          auxiliaryDlls: [],
          ownedFiles: ['plugins/GakuBurstBridge.dll'],
          autoStaged: false,
        },
      },
      localPlugins: [
        {
          dllFilename: 'GakuMarket.dll',
          pluginId: 'gaku.market',
          name: 'GakuMarket',
          version: '1.0.0',
          subVersion: '',
          loadState: 6,
          configuredEnabled: true,
          isSystemPlugin: true,
          isAuxiliary: false,
          hasWebPanel: true,
          hasImGuiPanel: false,
          statusReason: '',
        },
        {
          dllFilename: 'GakuMotion.dll',
          pluginId: 'gaku.motion',
          name: 'GakuMotion',
          version: '0.7.0',
          subVersion: '',
          loadState: 6,
          configuredEnabled: true,
          isSystemPlugin: false,
          isAuxiliary: false,
          hasWebPanel: false,
          hasImGuiPanel: true,
          statusReason: '',
        },
      ],
      stagedOperations: [],
      autoStageHistory: [
        {
          txId: 'tx-seed-1',
          packageId: 'gaku.market',
          fromVersion: '0.9.0',
          toVersion: '1.0.0',
          timestampUtc: '2026-12-01T09:00:00Z',
          status: 'applied',
          detail: 'Magpie auto-stage',
        },
      ],
      lastApplyResult: {
        present: true,
        timestampUtc: '2026-12-01T09:00:05Z',
        mode: 'pre-load',
        appliedCount: 1,
        failedCount: 0,
        deferredCount: 0,
      },
      discovery: {
        snapshotGeneratedAtUtc: '2026-12-01T12:00:00Z',
        snapshotStale: false,
        usedLiveGithubScan: false,
        warnings: [],
      },
      busy: { active: false, jobKind: '' },
      appearance: { theme: resolvePreviewThemeFromUrl(), uiScale: 1 },
      ...initial,
    }
  }

  private emit<E extends MarketEventName>(event: E, payload: MarketEvents[E]): void {
    const set = this.handlers.get(event)
    if (set) for (const fn of set) (fn as (p: unknown) => void)(clone(payload))
  }

  simulateHostLanguageChange(language: UiLanguage): void {
    this.snapshot.settings.language = language
    this.emit('language.changed', { language })
  }

  async request<M extends MarketMethodName>(
    method: M,
    params?: MarketMethods[M]['params'],
  ): Promise<MarketMethods[M]['result']> {
    const p = (params ?? {}) as Record<string, unknown>
    switch (method) {
      case 'bridge.hello':
        return { protocol: 1, sessionId: 1, pluginVersion: '1.0.0', capabilities: ['shell.setTextInputActive'] } as MarketMethods[M]['result']
      case 'bridge.ping':
        return { pong: true } as MarketMethods[M]['result']
      case 'appearance.get':
        return clone(this.snapshot.appearance) as MarketMethods[M]['result']
      case 'shell.setTextInputActive':
        return {} as MarketMethods[M]['result']
      case 'state.get':
        return clone(this.snapshot) as MarketMethods[M]['result']
      case 'catalog.refresh': {
        this.snapshot.discovery.usedLiveGithubScan = Boolean(p.forceLiveScan)
        this.emit('state.changed', this.snapshot)
        this.emit('job.completed', { jobId: 'mock-refresh', kind: 'catalog.refresh', ok: true, message: 'Catalog refreshed' })
        return { jobId: 'mock-refresh', started: true } as MarketMethods[M]['result']
      }
      case 'catalog.getDetail': {
        const repoHint = typeof p.repoFullName === 'string' ? p.repoFullName.toLowerCase() : ''
        const entry =
          this.snapshot.catalog.find(
            (c) => c.id === p.packageId && (!repoHint || (c.repoFullName ?? '').toLowerCase() === repoHint),
          ) ?? this.snapshot.catalog.find((c) => c.id === p.packageId)
        if (!entry) throw new Error('Not found')
        const requestId = (p.requestId as string) || 'mock-detail-1'
        const reqLang = (p.lang as string) || this.snapshot.settings.language
        this.requestedDetailLangs.push(reqLang)
        if (this.detailDelayMs > 0) {
          const entryKey = entry.entryKey || entry.id
          const fetchedSet = this.fetchedLangsByEntry.get(entryKey) ?? new Set<string>()
          this.fetchedLangsByEntry.set(entryKey, fetchedSet)
          const buildScopedEntry = () => {
            const fullEntry = clone(entry)
            const scopedReadmes: Record<string, string> = {}
            for (const k of fetchedSet) {
              if (entry.readmeByLang?.[k]) scopedReadmes[k] = entry.readmeByLang[k]
            }
            fullEntry.readmeByLang = scopedReadmes
            fullEntry.attemptedReadmeLangs = Array.from(fetchedSet)
            return fullEntry
          }
          const baseEntry = buildScopedEntry()
          const timer = setTimeout(() => {
            this.detailTimers.delete(requestId)
            fetchedSet.add(reqLang)
            fetchedSet.add('default')
            this.emit('detail.loaded', {
              requestId,
              packageId: entry.id,
              repoFullName: entry.repoFullName,
              lang: reqLang,
              entry: buildScopedEntry(),
            })
          }, this.detailDelayMs)
          this.detailTimers.set(requestId, timer)
          return { requestId, loading: true, entry: baseEntry } as MarketMethods[M]['result']
        }
        const fullEntry = clone(entry)
        fullEntry.attemptedReadmeLangs = Array.from(
          new Set([...(fullEntry.attemptedReadmeLangs ?? []), reqLang, 'default']),
        )
        return { requestId, loading: false, entry: fullEntry } as MarketMethods[M]['result']
      }
      case 'catalog.cancelDetail': {
        const reqId = typeof p.requestId === 'string' ? p.requestId : ''
        this.cancelledDetailRequests.push(reqId)
        if (reqId && this.detailTimers.has(reqId)) {
          clearTimeout(this.detailTimers.get(reqId)!)
          this.detailTimers.delete(reqId)
        } else if (!reqId) {
          for (const t of this.detailTimers.values()) clearTimeout(t)
          this.detailTimers.clear()
        }
        return { cancelled: true } as MarketMethods[M]['result']
      }
      case 'package.planInstall': {
        const repoHint = typeof p.repoFullName === 'string' ? p.repoFullName.toLowerCase() : ''
        const entry =
          this.snapshot.catalog.find(
            (c) => c.id === p.packageId && (!repoHint || (c.repoFullName ?? '').toLowerCase() === repoHint),
          ) ?? this.snapshot.catalog.find((c) => c.id === p.packageId)
        if (!entry) throw new Error('Not found')
        const local = findLocalMatchForCatalogEntry(entry, this.snapshot)
        const rec = local.receipt
        const pinnedSource = rec && local.isSameRepoInstalled && entry.allSources.some(
          (source) => source.feedId === rec.originFeedId && source.tier === rec.originTier,
        )
        const targetFeed = (p.feedId as string) || (pinnedSource ? rec.originFeedId : entry.primaryFeedId)
        const crossRepoConflict = Boolean(rec && local.hasConflictingInstall && !p.confirmReplace)
        const localManual = !rec && entry.id !== 'gakuloader.core' ? local.localPlugin : undefined
        const localManualConflict = Boolean(localManual && !p.confirmReplace && !p.confirmOverwrite)
        const requiresReplacement = crossRepoConflict || localManualConflict
        const originSwitchNeeded = Boolean(
          !requiresReplacement && !p.confirmReplace && rec && rec.originFeedId !== targetFeed && !p.confirmOriginSwitch,
        )
        const pref = getReleasePreferences(this.snapshot, entry.id)
        const channel = (p.channel as ReleaseChannel | undefined) ?? pref.channel
        const requestedVer = (p.version as string | undefined) || pref.pinnedVersion
        const chosenRel = selectCandidateRelease(entry, channel, requestedVer, rec)
        const switchingOrigin = local.hasConflictingInstall || Boolean(rec && rec.originFeedId !== targetFeed)
        const order = comparePackageVersion(local.installedVersion, local.installedRevision, chosenRel?.version, chosenRel?.revision)
        const isDowngrade = !switchingOrigin && order > 0
        const noChange = local.isSameRepoInstalled && !switchingOrigin && order === 0
        const blockedVersion = noChange || (isDowngrade && !p.version)
        const plan: InstallPlan = {
          allowed: !entry.withdrawn.withdrawn && Boolean(chosenRel) && !requiresReplacement && !originSwitchNeeded && !blockedVersion,
          requiresReplacement,
          conflictingPackageId: crossRepoConflict
            ? rec?.packageId
            : localManualConflict
              ? localManual?.pluginId
              : undefined,
          conflictingRepo: crossRepoConflict
            ? rec?.repoFullName
            : localManualConflict
              ? 'local-manual'
              : undefined,
          conflictingVersion: crossRepoConflict
            ? rec?.version
            : localManualConflict
              ? localManual?.version
              : undefined,
          blockReason: entry.withdrawn.withdrawn
            ? entry.withdrawn.reason
            : !chosenRel
              ? 'No release asset available'
              : crossRepoConflict && rec
                ? `Conflicting repository installed for ${entry.id} (${rec.repoFullName} v${rec.version}). Replace existing plugin to install from ${entry.repoFullName}.`
                : localManualConflict
                  ? `Unmanaged local plugin already installed for ${entry.id} (${localManual?.dllFilename}). Confirm overwrite to continue.`
                  : originSwitchNeeded && rec
                    ? `Origin Pinning: installed from ${rec.originTier} (${rec.originFeedId}), candidate is ${entry.primaryTier} (${targetFeed}).`
                    : blockedVersion ? 'No newer release available' : '',
          originPin: {
            pinned: Boolean(rec),
            originMatches: !rec || (!crossRepoConflict && rec.originFeedId === targetFeed),
            pinnedTier: rec?.originTier ?? 'local-manual',
            pinnedFeedId: rec?.originFeedId ?? '',
            pinnedOriginUrl: rec?.originUrl ?? '',
            candidateTier: entry.primaryTier,
            candidateFeedId: targetFeed,
            candidateOriginUrl: entry.primarySourceUrl,
            requiresUserConfirmation: originSwitchNeeded,
            message: originSwitchNeeded ? 'Origin switch requires user confirmation.' : '',
          },
          steps: chosenRel
            ? [
                {
                  packageId: entry.id,
                  name: entry.name,
                  kind: entry.kind,
                  targetVersion: chosenRel.version,
                  targetRevision: chosenRel.revision ?? null,
                  releaseTag: chosenRel.releaseTag,
                  tier: entry.primaryTier,
                  feedId: targetFeed,
                  repoFullName: entry.repoFullName,
                  isDependency: false,
                  isUpdate: !switchingOrigin && order < 0,
                  isDowngrade,
                  isReplacement: switchingOrigin || Boolean(localManual),
                  requiresCoreUpdater: entry.kind === 'loader',
                },
              ]
            : [],
          optionalRecommendations: [],
          warnings: entry.unreviewed ? ['Unreviewed GitHub repository'] : [],
          conflicts: [],
          fileOwnershipConflicts: [],
        }
        return plan as MarketMethods[M]['result']
      }
      case 'package.install': {
        const repoHint = typeof p.repoFullName === 'string' ? p.repoFullName.toLowerCase() : ''
        const entry =
          this.snapshot.catalog.find(
            (c) => c.id === p.packageId && (!repoHint || (c.repoFullName ?? '').toLowerCase() === repoHint),
          ) ?? this.snapshot.catalog.find((c) => c.id === p.packageId)
        const pref = getReleasePreferences(this.snapshot, String(p.packageId))
        const channel = (p.channel as ReleaseChannel | undefined) ?? pref.channel
        const requestedVer = (p.version as string | undefined) || pref.pinnedVersion
        const chosenRel = entry && selectCandidateRelease(entry, channel, requestedVer, this.snapshot.receipts[entry.id])
        if (entry && chosenRel) {
          this.snapshot.stagedOperations = this.snapshot.stagedOperations.filter((o) => o.packageId !== entry.id)
          this.snapshot.stagedOperations.push({
            txId: `tx-mock-${entry.id}`,
            packageId: entry.id,
            kind: entry.kind,
            action: this.snapshot.receipts[entry.id] ? 'update' : 'install',
            targetVersion: chosenRel.version,
            targetRevision: chosenRel.revision ?? null,
            requiresCoreUpdater: entry.kind === 'loader',
            fileCount: 1,
          })
          this.snapshot.host.pendingUpdateCount = this.snapshot.stagedOperations.length
          this.emit('state.changed', this.snapshot)
          this.emit('job.completed', { jobId: 'mock-install', kind: 'package.install', ok: true, message: `Staged ${entry.id}` })
        }
        return { jobId: 'mock-install', started: true } as MarketMethods[M]['result']
      }
      case 'package.uninstall': {
        const pkgId = String(p.packageId)
        const installedIds = new Set<string>(Object.keys(this.snapshot.receipts))
        for (const lp of this.snapshot.localPlugins) {
          if (lp.pluginId) installedIds.add(lp.pluginId)
        }
        const dependents: string[] = []
        for (const otherId of installedIds) {
          if (otherId === pkgId) continue
          const rec = this.snapshot.receipts[otherId]
          const recRepo = (rec?.repoFullName ?? '').toLowerCase()
          const catEntry =
            this.snapshot.catalog.find(
              (c) => c.id === otherId && (!recRepo || (c.repoFullName ?? '').toLowerCase() === recRepo),
            ) ?? this.snapshot.catalog.find((c) => c.id === otherId)
          if (catEntry?.dependencies.some((d) => d.kind === 'required' && d.id === pkgId)) {
            dependents.push(otherId)
          }
        }
        if (dependents.length > 0) {
          throw new BridgeError(
            'dependency_blocked',
            `Required by installed package(s): ${dependents.join(', ')}`,
            { dependents },
          )
        }
        const rec = this.snapshot.receipts[pkgId]
        this.snapshot.stagedOperations.push({
          txId: `tx-uninst-${pkgId}`,
          packageId: pkgId,
          kind: rec?.kind ?? 'plugin',
          action: 'uninstall',
          targetVersion: '',
          requiresCoreUpdater: false,
          fileCount: rec?.ownedFiles.length ?? 0,
        })
        this.emit('state.changed', this.snapshot)
        return { txId: `tx-uninst-${pkgId}`, packageId: pkgId } as MarketMethods[M]['result']
      }
      case 'package.setEnabled': {
        const lp = this.snapshot.localPlugins.find((x) => x.dllFilename === p.dllFilename)
        if (lp) lp.configuredEnabled = Boolean(p.enabled)
        this.emit('state.changed', this.snapshot)
        return { dllFilename: String(p.dllFilename), enabled: Boolean(p.enabled) } as MarketMethods[M]['result']
      }
      case 'package.setPreferences': {
        const id = String(p.packageId)
        const cur = this.snapshot.packagePrefs[id] ?? { channel: 'stable', pinnedVersion: '', autoStageOptOut: false }
        this.snapshot.packagePrefs[id] = {
          channel: (p.channel as 'stable' | 'prerelease') ?? cur.channel,
          pinnedVersion: (p.pinnedVersion as string) ?? cur.pinnedVersion,
          autoStageOptOut: (p.autoStageOptOut as boolean) ?? cur.autoStageOptOut,
        }
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'updates.stageAllOfficial': {
        this.snapshot.stagedOperations.push({
          txId: 'tx-mock-loader',
          packageId: 'gakuloader.core',
          kind: 'loader',
          action: 'update',
          targetVersion: '1.3.0',
          requiresCoreUpdater: true,
          fileCount: 4,
        })
        this.snapshot.host.updaterArmedOnExit = true
        this.emit('state.changed', this.snapshot)
        this.emit('job.completed', { jobId: 'mock-stage', kind: 'updates.stageAllOfficial', ok: true, message: 'Staged 1 official update' })
        return { jobId: 'mock-stage', started: true } as MarketMethods[M]['result']
      }
      case 'updates.armOnExit': {
        this.snapshot.host.updaterArmedOnExit = Boolean(p.armed)
        this.emit('state.changed', this.snapshot)
        return { armed: this.snapshot.host.updaterArmedOnExit } as MarketMethods[M]['result']
      }
      case 'updates.applyNow':
        return { exiting: true } as MarketMethods[M]['result']
      case 'updates.cancelStaged': {
        this.snapshot.stagedOperations = p.txId
          ? this.snapshot.stagedOperations.filter((x) => x.txId !== p.txId)
          : []
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'feeds.add': {
        this.snapshot.customFeeds.push({
          id: String(p.id),
          name: String(p.name),
          url: String(p.url),
          enabled: true,
          expectedSha256: String(p.expectedSha256 ?? ''),
          lastFetchedUtc: '',
          lastError: '',
        })
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'feeds.update': {
        const f = this.snapshot.customFeeds.find((x) => x.id === p.id)
        if (f && typeof p.enabled === 'boolean') f.enabled = p.enabled
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'feeds.remove': {
        this.snapshot.customFeeds = this.snapshot.customFeeds.filter((x) => x.id !== p.id)
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'settings.update': {
        Object.assign(this.snapshot.settings, {
          ...(p.proxyMode !== undefined ? { proxyMode: p.proxyMode } : {}),
          ...(p.proxyHost !== undefined ? { proxyHost: p.proxyHost } : {}),
          ...(p.proxyPort !== undefined ? { proxyPort: p.proxyPort } : {}),
          ...(p.chinaMirrorEnabled !== undefined ? { chinaMirrorEnabled: p.chinaMirrorEnabled } : {}),
          ...(p.mirrorPrefix !== undefined ? { mirrorPrefix: p.mirrorPrefix } : {}),
          ...(p.autoStageOfficial !== undefined ? { autoStageOfficial: p.autoStageOfficial } : {}),
          ...(p.includeGithubDiscovered !== undefined ? { includeGithubDiscovered: p.includeGithubDiscovered } : {}),
          ...(p.resultTypes !== undefined ? { resultTypes: { ...this.snapshot.settings.resultTypes, ...p.resultTypes } } : {}),
          ...(p.githubPat ? { hasGithubPat: true } : {}),
          ...(p.clearGithubPat ? { hasGithubPat: false } : {}),
        })
        this.emit('state.changed', this.snapshot)
        return {} as MarketMethods[M]['result']
      }
      case 'link.open':
        return {} as MarketMethods[M]['result']
      default:
        return {} as MarketMethods[M]['result']
    }
  }

  on<E extends MarketEventName>(event: E, handler: (payload: MarketEvents[E]) => void): () => void {
    let set = this.handlers.get(event)
    if (!set) {
      set = new Set()
      this.handlers.set(event, set)
    }
    set.add(handler as (payload: never) => void)
    return () => set?.delete(handler as (payload: never) => void)
  }

  close(): void {
    for (const t of this.detailTimers.values()) clearTimeout(t)
    this.detailTimers.clear()
    this.handlers.clear()
  }
}
