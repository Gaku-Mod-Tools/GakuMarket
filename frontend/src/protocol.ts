import type { RequestOptions } from '@/bridge/protocol'

export type TrustTier = 'official' | 'curated' | 'custom-feed' | 'github-discovered' | 'local-manual'
export type DistributionChannel = 'community' | 'author'
export type ReviewStatus = 'reviewed' | 'unreviewed'
export type ResultCategory = 'reviewed' | 'unreviewed-plugin' | 'potential-compatible' | 'other-mod'
export type CatalogSortMode = 'recent-updated' | 'newest-added' | 'name'
export type ReleaseChannel = 'stable' | 'prerelease'
export type ProxyMode = 'system' | 'direct' | 'http' | 'socks5'
export type UiLanguage = 'zh-CN' | 'zh-TW' | 'en' | 'ja'

export interface ReleaseAssetInfo {
  version: string
  revision?: number | null
  releaseTag?: string
  prerelease: boolean
  publishedAtUtc: string
  downloadUrl: string
  assetName: string
  sha256: string
  releaseNotes: string
  sizeBytes: number
}

export interface ProvenanceSource {
  tier: TrustTier
  feedId: string
  feedName: string
  sourceUrl: string
  repoFullName: string
  hasRelease: boolean
  releases: ReleaseAssetInfo[]
}

export interface WithdrawnInfo {
  withdrawn: boolean
  reason: string
  replacementId: string
  severity: string
}

export interface CompatibilityRecord {
  source: 'registry' | 'manifest'
  status?: '' | 'compatible' | 'conflict'
  minLoaderVersion?: string
  abiVersion?: number
  conflicts: ManifestConflict[]
  note?: string
  localizedNotes?: Record<string, string>
}

export interface ManifestDependency {
  id: string
  versionRange: string
  kind: 'required' | 'optional'
}

export interface ManifestConflict {
  id: string
  versionRange: string
  reason: string
}

export interface UpstreamInfo {
  repositoryUrl: string
  relationship: string
  authors?: string[]
  baseVersion?: string
}

export interface OwnerProfile {
  login: string
  displayName?: string
  avatarUrl?: string
  profileUrl?: string
}

export interface CatalogEntry {
  id: string
  entryKey?: string
  repoFullName?: string
  defaultBranch?: string
  kind: 'plugin' | 'system-plugin' | 'loader' | 'component'
  systemPlugin: boolean
  name: string
  localizedNames: Record<string, string>
  summary: string
  localizedSummaries: Record<string, string>
  localizedReadmes?: Record<string, string>
  version?: string
  revision?: number | null
  icon?: string
  iconDark?: string
  iconUrl?: string
  iconDarkUrl?: string
  authors: string[]
  maintainers: string[]
  license: string
  categories: string[]
  tags: string[]
  repositoryUrl: string
  issuesUrl: string
  homepageUrl: string
  minLoaderVersion: string
  entryDll: string
  auxiliaryDlls: string[]
  dependencies: ManifestDependency[]
  conflicts: ManifestConflict[]
  primaryTier: TrustTier
  primaryFeedId: string
  primarySourceUrl: string
  distributionChannel: DistributionChannel
  reviewStatus: ReviewStatus
  hasRelease: boolean
  hasPublishedRelease?: boolean
  unreviewed: boolean
  resultCategory?: ResultCategory
  unconfirmedCompatibility?: boolean
  withdrawn: WithdrawnInfo
  compatibility?: CompatibilityRecord
  allSources: ProvenanceSource[]
  releases: ReleaseAssetInfo[]
  owner?: OwnerProfile
  upstream?: UpstreamInfo
  stars?: number
  addedAtUtc?: string
  pushedAtUtc?: string
  latestReleaseAtUtc?: string
  manifestUpdatedAtUtc?: string
  effectiveUpdatedAtUtc?: string
  readmeByLang?: Record<string, string>
  attemptedReadmeLangs?: string[]
  changelog?: string
  changelogFetched?: boolean
}

export interface InstallReceipt {
  schema: string
  packageId: string
  kind: string
  version: string
  revision?: number | null
  releaseTag?: string
  originTier: TrustTier
  originFeedId: string
  originUrl: string
  repoFullName?: string
  repositoryUrl?: string
  channel: ReleaseChannel
  pinnedVersion: string
  installedAtUtc: string
  sha256: string
  assetName?: string
  entryDll: string
  auxiliaryDlls: string[]
  ownedFiles: string[]
  autoStaged: boolean
}

export interface LocalPluginInfo {
  dllFilename: string
  pluginId: string
  name: string
  version: string
  revision?: number | null
  subVersion: string
  loadState: number
  configuredEnabled: boolean
  isSystemPlugin: boolean
  isAuxiliary: boolean
  hasWebPanel: boolean
  hasImGuiPanel: boolean
  statusReason: string
  runtimeRepositoryUrl?: string
  runtimeReleaseUrl?: string
  runtimeMaintainers?: string[]
  peFileVersion?: string
  versionSource?: 'plugin-abi' | 'pe-resource' | 'unknown'
  receipt?: InstallReceipt
}

export interface StagedOperationSummary {
  txId: string
  packageId: string
  kind: string
  action: 'install' | 'update' | 'uninstall'
  targetVersion: string
  targetRevision?: number | null
  requiresCoreUpdater: boolean
  fileCount: number
}

export interface CustomFeedSubscription {
  id: string
  name: string
  url: string
  enabled: boolean
  expectedSha256: string
  lastFetchedUtc: string
  lastError: string
}

export interface PackagePreference {
  channel: ReleaseChannel
  pinnedVersion: string
  autoStageOptOut: boolean
}

export interface AutoStageHistoryEntry {
  txId: string
  packageId: string
  fromVersion: string
  fromRevision?: number | null
  toVersion: string
  toRevision?: number | null
  timestampUtc: string
  status: string
  detail: string
}

export interface HostBuildSnapshot {
  loaderVersion: string
  pluginAbiVersion: number
  updaterPresent: boolean
  pendingUpdateCount: number
  updaterArmedOnExit: boolean
  gameRoot: string
  localRoot: string
  pluginsRoot: string
  stagingRoot: string
  updaterPath: string
}

export interface ResultTypeFilters {
  reviewed: boolean
  unreviewedPlugin: boolean
  potentialCompatible: boolean
  otherMod: boolean
}

export interface MarketSettings {
  language: UiLanguage
  proxyMode: ProxyMode
  proxyHost: string
  proxyPort: number
  chinaMirrorEnabled: boolean
  mirrorPrefix: string
  hasGithubPat: boolean
  autoStageOfficial: boolean
  includeGithubDiscovered: boolean
  resultTypes?: ResultTypeFilters
  defaultChannel: ReleaseChannel
  snapshotMaxAgeHours: number
}

export interface MarketAppearance {
  theme: number
  uiScale: number
}

export interface MarketSnapshot {
  host: HostBuildSnapshot
  settings: MarketSettings
  customFeeds: CustomFeedSubscription[]
  packagePrefs: Record<string, PackagePreference>
  catalog: CatalogEntry[]
  receipts: Record<string, InstallReceipt>
  localPlugins: LocalPluginInfo[]
  stagedOperations: StagedOperationSummary[]
  autoStageHistory: AutoStageHistoryEntry[]
  lastApplyResult: {
    present: boolean
    timestampUtc: string
    mode: string
    appliedCount: number
    failedCount: number
    deferredCount: number
  }
  discovery: {
    snapshotGeneratedAtUtc: string
    snapshotStale: boolean
    usedLiveGithubScan: boolean
    warnings: string[]
  }
  busy: {
    active: boolean
    jobKind: string
  }
  appearance: MarketAppearance
}

export interface OriginPinStatus {
  pinned: boolean
  originMatches: boolean
  pinnedTier: TrustTier
  pinnedFeedId: string
  pinnedOriginUrl: string
  candidateTier: TrustTier
  candidateFeedId: string
  candidateOriginUrl: string
  requiresUserConfirmation: boolean
  message: string
}

export interface PlannedInstallStep {
  packageId: string
  name: string
  kind: string
  targetVersion: string
  targetRevision?: number | null
  releaseTag?: string
  tier: TrustTier
  feedId: string
  repoFullName?: string
  isDependency: boolean
  isUpdate: boolean
  isDowngrade?: boolean
  isReplacement?: boolean
  requiresCoreUpdater: boolean
}

export interface InstallPlan {
  allowed: boolean
  blockReason: string
  requiresReplacement?: boolean
  requiresOverwrite?: boolean
  unmanagedFiles?: string[]
  conflictingPackageId?: string
  conflictingRepo?: string
  conflictingVersion?: string
  originPin: OriginPinStatus
  steps: PlannedInstallStep[]
  optionalRecommendations: string[]
  warnings: string[]
  conflicts: string[]
  fileOwnershipConflicts: string[]
}

export type MarketMethods = {
  'bridge.hello': { params: Record<string, never>; result: { protocol: number; sessionId: number; pluginVersion: string; capabilities: string[] } }
  'bridge.ping': { params: Record<string, never>; result: { pong: boolean } }
  'appearance.get': { params: Record<string, never>; result: MarketAppearance }
  'shell.setTextInputActive': { params: { active: boolean }; result: Record<string, never> }
  'state.get': { params: Record<string, never>; result: MarketSnapshot }
  'catalog.refresh': { params: { forceLiveScan?: boolean; forceHttpRefresh?: boolean }; result: { jobId: string; started: boolean } }
  'catalog.getDetail': {
    params: { packageId: string; repoFullName?: string; lang?: string; requestId?: string }
    result: { requestId: string; loading: boolean; entry: CatalogEntry }
  }
  'catalog.cancelDetail': {
    params: { requestId?: string }
    result: { cancelled: boolean }
  }
  'package.planInstall': {
    params: {
      packageId: string
      repoFullName?: string
      version?: string
      channel?: ReleaseChannel
      confirmOriginSwitch?: boolean
      confirmReplace?: boolean
      confirmOverwrite?: boolean
      feedId?: string
    }
    result: InstallPlan
  }
  'package.install': {
    params: {
      packageId: string
      repoFullName?: string
      version?: string
      channel?: ReleaseChannel
      confirmOriginSwitch?: boolean
      confirmReplace?: boolean
      confirmOverwrite?: boolean
      feedId?: string
    }
    result: { jobId: string; started: boolean }
  }
  'package.uninstall': { params: { packageId: string; dllFilename?: string }; result: { txId: string; packageId: string } }
  'package.setEnabled': { params: { dllFilename: string; enabled: boolean }; result: { dllFilename: string; enabled: boolean } }
  'package.setPreferences': {
    params: { packageId: string; channel?: ReleaseChannel; pinnedVersion?: string; autoStageOptOut?: boolean }
    result: Record<string, never>
  }
  'package.switchOrigin': { params: { packageId: string; feedId: string; tier: TrustTier; sourceUrl: string }; result: InstallReceipt }
  'updates.stageAllOfficial': { params: Record<string, never>; result: { jobId: string; started: boolean } }
  'updates.armOnExit': { params: { armed: boolean }; result: { armed: boolean } }
  'updates.applyNow': { params: { launchUpdaterOnExit?: boolean }; result: { exiting: boolean } }
  'updates.cancelStaged': { params: { txId?: string }; result: Record<string, never> }
  'feeds.list': { params: Record<string, never>; result: { feeds: CustomFeedSubscription[] } }
  'feeds.add': { params: { id: string; name: string; url: string; enabled?: boolean; expectedSha256?: string }; result: Record<string, never> }
  'feeds.update': { params: { id: string; name?: string; url?: string; enabled?: boolean; expectedSha256?: string }; result: Record<string, never> }
  'feeds.remove': { params: { id: string }; result: Record<string, never> }
  'settings.update': {
    params: Partial<Omit<MarketSettings, 'hasGithubPat' | 'language'>> & { githubPat?: string; clearGithubPat?: boolean }
    result: Record<string, never>
  }
  'link.open': { params: { url: string }; result: Record<string, never> }
}

export type MarketEvents = {
  'state.changed': MarketSnapshot
  'appearance.changed': MarketAppearance
  'language.changed': { language: UiLanguage }
  'job.completed': { jobId: string; kind: string; ok: boolean; message: string }
  'detail.loaded': { requestId: string; packageId: string; repoFullName?: string; lang: string; entry: CatalogEntry }
  'detail.failed': { requestId: string; packageId: string; repoFullName?: string; lang: string; error: string }
  'bridge.closed': { reason: string }
}

export type MarketMethodName = keyof MarketMethods & string
export type MarketEventName = keyof MarketEvents & string

export interface MarketBridgeClient {
  readonly kind: 'webview2' | 'mock'
  request<M extends MarketMethodName>(
    method: M,
    params?: MarketMethods[M]['params'],
    options?: RequestOptions,
  ): Promise<MarketMethods[M]['result']>
  on<E extends MarketEventName>(event: E, handler: (payload: MarketEvents[E]) => void): () => void
  close(): void
}
