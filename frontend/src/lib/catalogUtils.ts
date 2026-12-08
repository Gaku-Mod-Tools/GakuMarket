import { pickLocalizedText, t, tf } from '@/i18n'
import type {
  CatalogEntry,
  CatalogSortMode,
  InstallReceipt,
  LocalPluginInfo,
  MarketSnapshot,
  ReleaseAssetInfo,
  ReleaseChannel,
  UiLanguage,
} from '@/protocol'

export function extractRepoHost(repoOrUrl?: string): string {
  if (!repoOrUrl) return ''
  const lower = repoOrUrl.trim().toLowerCase()
  if (lower.startsWith('https://github.com/') || lower.startsWith('http://github.com/')) {
    return 'github.com'
  }
  if (lower.startsWith('https://gitee.com/') || lower.startsWith('http://gitee.com/')) {
    return 'gitee.com'
  }
  return ''
}

export function isExternalDownloadEntry(entry: CatalogEntry): boolean {
  return entry.resultCategory === 'potential-compatible' ||
    (entry.resultCategory == null && entry.unconfirmedCompatibility === true)
}

export function getRepositoryReleasesUrl(repositoryUrl: string): string {
  try {
    const url = new URL(repositoryUrl)
    if (!['https:', 'http:'].includes(url.protocol) || url.username || url.password || url.port ||
        !['github.com', 'gitee.com'].includes(url.hostname)) return ''
    const match = /^\/([\w.-]+)\/([\w.-]+)\/?$/.exec(url.pathname)
    if (!match) return ''
    const repo = match[2].replace(/\.git$/i, '')
    if (!repo || repo === '.' || repo === '..') return ''
    return `https://${url.hostname}/${match[1]}/${repo}/releases`
  } catch {
    return ''
  }
}

export function normalizeRepoFullName(repoOrUrl?: string): string {
  if (!repoOrUrl) return ''
  const trimmed = repoOrUrl.trim()
  if (!trimmed) return ''
  for (const prefix of ['https://github.com/', 'http://github.com/', 'https://gitee.com/', 'http://gitee.com/']) {
    if (trimmed.toLowerCase().startsWith(prefix)) {
      const rest = trimmed.slice(prefix.length)
      const parts = rest.split(/[/?#]/).filter(Boolean)
      if (parts.length >= 2) {
        return `${parts[0]}/${parts[1].replace(/\.git$/i, '')}`.toLowerCase()
      }
      return ''
    }
  }
  return trimmed.toLowerCase()
}

export function sameRepoIdentity(
  repoA?: string,
  urlA?: string,
  repoB?: string,
  urlB?: string,
): boolean {
  const nameA = normalizeRepoFullName(repoA || urlA)
  const nameB = normalizeRepoFullName(repoB || urlB)
  if (!nameA || !nameB) return false
  if (nameA !== nameB) return false
  const hostA = extractRepoHost(urlA || repoA)
  const hostB = extractRepoHost(urlB || repoB)
  if (hostA && hostB && hostA !== hostB) return false
  return true
}

export function getEntryKey(entry: Pick<CatalogEntry, 'id' | 'entryKey' | 'repoFullName' | 'repositoryUrl'>): string {
  if (entry.entryKey) return entry.entryKey
  const repo = normalizeRepoFullName(entry.repoFullName || entry.repositoryUrl)
  return repo ? `${entry.id}#${repo}` : entry.id
}

export function getMaintainerDisplay(entry: CatalogEntry, lang: UiLanguage): string {
  if (entry.distributionChannel === 'community') {
    return t(lang, 'channelCommunity')
  }
  return entry.maintainers?.[0] || entry.owner?.login || entry.authors?.[0] || ''
}

export function formatCardVersion(entry: CatalogEntry, catalog: CatalogEntry[], version?: string): string {
  const raw = version ?? (entry.releases[0]?.version || entry.version || '')
  if (!raw) return ''
  if (entry.upstream?.relationship?.toLowerCase() === 'fork' && !raw.includes('+')) {
    let baseVer = entry.upstream.baseVersion ? entry.upstream.baseVersion.split('+')[0] : ''
    if (!baseVer) {
      const targetUpRepo = normalizeRepoFullName(entry.upstream.repositoryUrl)
      const selfRepo = normalizeRepoFullName(entry.repoFullName || entry.repositoryUrl)
      const upstreamEntry =
        (targetUpRepo
          ? catalog.find((c) => normalizeRepoFullName(c.repoFullName || c.repositoryUrl) === targetUpRepo)
          : undefined) ??
        catalog.find(
          (c) =>
            c.id === entry.id &&
            normalizeRepoFullName(c.repoFullName || c.repositoryUrl) !== selfRepo &&
            c.upstream?.relationship?.toLowerCase() !== 'fork',
        )
      const upRaw = upstreamEntry?.releases[0]?.version || upstreamEntry?.version || ''
      if (upRaw) {
        baseVer = upRaw.split('+')[0]
      }
    }
    return `${baseVer || 'upstream'}+fork.${raw}`
  }
  return raw
}

export function matchesInstalledReceipt(entry: CatalogEntry, receipt: InstallReceipt | undefined): boolean {
  if (!receipt) return false
  const recRepo = normalizeRepoFullName(receipt.repoFullName || receipt.repositoryUrl)
  const entRepo = normalizeRepoFullName(entry.repoFullName || entry.repositoryUrl)
  if (recRepo && entRepo) {
    return sameRepoIdentity(receipt.repoFullName, receipt.repositoryUrl, entry.repoFullName, entry.repositoryUrl)
  }
  return true
}

function parseIsoEpochMs(iso?: string): number {
  if (!iso) return Number.NaN
  return Date.parse(iso)
}

function compareIsoDesc(a?: string, b?: string): number {
  const ta = parseIsoEpochMs(a)
  const tb = parseIsoEpochMs(b)
  const va = Number.isFinite(ta)
  const vb = Number.isFinite(tb)
  if (va && vb) {
    if (ta > tb) return -1
    if (ta < tb) return 1
    return 0
  }
  if (va !== vb) return va ? -1 : 1
  return 0
}

export function sortCatalogEntries(
  entries: CatalogEntry[],
  mode: CatalogSortMode,
  lang: UiLanguage,
): CatalogEntry[] {
  const out = [...entries]
  out.sort((a, b) => {
    const nameA = pickLocalizedText(a.name, a.localizedNames, lang)
    const nameB = pickLocalizedText(b.name, b.localizedNames, lang)

    if (mode === 'name') {
      const nameCmp = nameA.localeCompare(nameB, lang)
      if (nameCmp !== 0) return nameCmp
      return compareIsoDesc(a.effectiveUpdatedAtUtc, b.effectiveUpdatedAtUtc)
    }

    if (mode === 'newest-added') {
      const addCmp = compareIsoDesc(a.addedAtUtc, b.addedAtUtc)
      if (addCmp !== 0) return addCmp
      const updCmp = compareIsoDesc(a.effectiveUpdatedAtUtc, b.effectiveUpdatedAtUtc)
      if (updCmp !== 0) return updCmp
      return nameA.localeCompare(nameB, lang)
    }

    // Default: 'recent-updated'
    const updCmp = compareIsoDesc(a.effectiveUpdatedAtUtc, b.effectiveUpdatedAtUtc)
    if (updCmp !== 0) return updCmp
    const addCmp = compareIsoDesc(a.addedAtUtc, b.addedAtUtc)
    if (addCmp !== 0) return addCmp
    return nameA.localeCompare(nameB, lang)
  })
  return out
}

export interface ParsedSemVer {
  major: number
  minor: number
  patch: number
  prerelease: string[]
}

export function normalizeRevision(rev?: number | null): number | null {
  if (typeof rev === 'number' && Number.isInteger(rev) && rev >= 0 && rev <= 0xffffffff) {
    return rev
  }
  return null
}

export function parseSemVer(ver?: string | null): ParsedSemVer | null {
  if (!ver) return null
  const trimmed = ver.trim().replace(/^v/i, '')
  if (!trimmed) return null
  const plusIdx = trimmed.indexOf('+')
  const withoutBuild = plusIdx >= 0 ? trimmed.slice(0, plusIdx) : trimmed
  const dashIdx = withoutBuild.indexOf('-')
  const coreStr = dashIdx >= 0 ? withoutBuild.slice(0, dashIdx) : withoutBuild
  const preStr = dashIdx >= 0 ? withoutBuild.slice(dashIdx + 1) : ''
  if (dashIdx >= 0 && !preStr) return null

  const parts = coreStr.split('.')
  if (parts.length !== 3) return null
  const nums = parts.map(Number)
  if (parts.some((p) => !/^(0|[1-9]\d*)$/.test(p)) || nums.some((n) => n > 0xffffffff)) {
    return null
  }

  let prerelease: string[] = []
  if (preStr) {
    const preParts = preStr.split('.')
    if (preParts.some((seg) => !seg || !/^[0-9A-Za-z-]+$/.test(seg))) {
      return null
    }
    prerelease = preParts
  }

  return {
    major: nums[0],
    minor: nums[1],
    patch: nums[2],
    prerelease,
  }
}

function comparePrereleaseIdent(a: string, b: string): number {
  const numA = /^\d+$/.test(a)
  const numB = /^\d+$/.test(b)
  if (numA && numB) {
    const va = Number(a)
    const vb = Number(b)
    if (va !== vb) return va < vb ? -1 : 1
    return 0
  }
  if (numA !== numB) return numA ? -1 : 1
  if (a === b) return 0
  return a < b ? -1 : 1
}

export function compareParsedSemVer(a: ParsedSemVer, b: ParsedSemVer): number {
  if (a.major !== b.major) return a.major < b.major ? -1 : 1
  if (a.minor !== b.minor) return a.minor < b.minor ? -1 : 1
  if (a.patch !== b.patch) return a.patch < b.patch ? -1 : 1

  const aPre = a.prerelease.length > 0
  const bPre = b.prerelease.length > 0
  if (!aPre && !bPre) return 0
  if (aPre && !bPre) return -1
  if (!aPre && bPre) return 1

  const len = Math.min(a.prerelease.length, b.prerelease.length)
  for (let i = 0; i < len; i++) {
    const cmp = comparePrereleaseIdent(a.prerelease[i], b.prerelease[i])
    if (cmp !== 0) return cmp
  }
  if (a.prerelease.length !== b.prerelease.length) {
    return a.prerelease.length < b.prerelease.length ? -1 : 1
  }
  return 0
}

/**
 * Compares two SemVer strings per SemVer 2.0.0 precedence (ignoring +build and subVersion).
 * Returns -1 if a < b, 1 if a > b, 0 if equal or unparseable.
 */
export function compareSemVer(aVer?: string | null, bVer?: string | null): number {
  const a = parseSemVer(aVer)
  const b = parseSemVer(bVer)
  if (!a || !b) return 0
  return compareParsedSemVer(a, b)
}

/**
 * Compares installed (curVer, curRev) against candidate (candVer, candRev).
 * Returns -1 when candidate is newer, 1 when candidate is older, and 0 when equal or indeterminate.
 * When SemVer is equal, revision is compared ONLY if both revisions are explicitly known (0 counts as known; null/undefined is unknown).
 */
export function comparePackageVersion(
  curVer?: string | null,
  curRev?: number | null,
  candVer?: string | null,
  candRev?: number | null,
): number {
  if (!curVer || !candVer) return 0
  const a = parseSemVer(curVer)
  const b = parseSemVer(candVer)
  if (!a || !b) return 0
  const sv = compareParsedSemVer(a, b)
  if (sv !== 0) return sv

  const r1 = normalizeRevision(curRev)
  const r2 = normalizeRevision(candRev)
  if (r1 === null || r2 === null) return 0
  if (r1 !== r2) return r1 < r2 ? -1 : 1
  return 0
}

export interface PackageUpdateCheckInput {
  sameOrigin: boolean
  currentVersion?: string | null
  currentRevision?: number | null
  candidateVersion?: string | null
  candidateRevision?: number | null
}

export function hasPackageUpdate(input: PackageUpdateCheckInput): boolean {
  if (!input.sameOrigin) return false
  if (!input.currentVersion || !input.candidateVersion) return false
  return (
    comparePackageVersion(
      input.currentVersion,
      input.currentRevision,
      input.candidateVersion,
      input.candidateRevision,
    ) < 0
  )
}

export function formatVersionWithRevision(
  ver?: string | null,
  rev?: number | null,
  opts?: { showZero?: boolean },
): string {
  if (!ver) return ''
  const clean = ver.trim().replace(/^v/i, '')
  if (!clean) return ''
  const normalizedRev = normalizeRevision(rev)
  if (normalizedRev !== null && (normalizedRev > 0 || (opts?.showZero && normalizedRev === 0))) {
    return `v${clean} (r${normalizedRev})`
  }
  return `v${clean}`
}

export function selectCandidateRelease(
  entry: CatalogEntry,
  channel: ReleaseChannel,
  pinnedVersion?: string,
  receipt?: InstallReceipt,
): ReleaseAssetInfo | undefined {
  const select = (releases: ReleaseAssetInfo[]) => {
    const eligible = releases.filter((r) =>
      pinnedVersion ? r.version === pinnedVersion : channel === 'prerelease' || !r.prerelease,
    )
    if (eligible.length === 0) return undefined
    return eligible.reduce((best, r) =>
      comparePackageVersion(best.version, best.revision, r.version, r.revision) < 0 ? r : best,
    )
  }
  const sourceReleases = getCandidateSourceReleases(entry, receipt)
  return (sourceReleases && select(sourceReleases)) ?? select(entry.releases)
}

export function getCandidateSourceReleases(entry: CatalogEntry, receipt?: InstallReceipt) {
  const pinnedSource = receipt && matchesInstalledReceipt(entry, receipt)
    ? entry.allSources.find((source) => source.feedId === receipt.originFeedId && source.tier === receipt.originTier)
    : undefined
  return (pinnedSource ?? entry.allSources[0])?.releases
}

export function getReleasePreferences(snapshot: MarketSnapshot, packageId: string, receipt = snapshot.receipts[packageId]) {
  const pref = snapshot.packagePrefs[packageId] ?? receipt
  return {
    channel: pref?.channel ?? snapshot.settings.defaultChannel,
    pinnedVersion: pref?.pinnedVersion ?? '',
  }
}

function satisfiesSimpleRange(version: string, range?: string): boolean {
  if (!range || range.trim() === '' || range.trim() === '*') return true
  const cur = parseSemVer(version)
  if (!cur) return true
  const branches = range.split('||')
  for (const branch of branches) {
    const tokens = branch.trim().split(/\s+/).filter(Boolean)
    if (tokens.length === 0) continue
    let ok = true
    for (const tok of tokens) {
      if (tok === '*') continue
      const m = /^(>=|<=|!=|>|<|=|~|\^)?(.+)$/.exec(tok)
      if (!m) continue
      const op = m[1] || '='
      const target = parseSemVer(m[2])
      if (!target) continue
      const cmp = compareParsedSemVer(cur, target)
      if (op === '>=' && cmp < 0) ok = false
      else if (op === '<=' && cmp > 0) ok = false
      else if (op === '>' && cmp <= 0) ok = false
      else if (op === '<' && cmp >= 0) ok = false
      else if (op === '!=' && cmp === 0) ok = false
      else if (op === '=' && cmp !== 0) ok = false
      else if ((op === '^' || op === '~') && cmp < 0) ok = false
    }
    if (ok) return true
  }
  return false
}

export interface EntryCompatibilityVerdict {
  status: 'compatible' | 'conflict' | 'unknown'
  source: 'registry' | 'manifest' | 'supplemental'
  tooltip: string
}

export function resolveEntryCompatibility(
  entry: CatalogEntry,
  snapshot: MarketSnapshot,
  lang: UiLanguage,
): EntryCompatibilityVerdict {
  const compat = entry.compatibility
  const rawSource: 'registry' | 'manifest' = compat?.source === 'registry' ? 'registry' : 'manifest'
  const minLoader = compat?.minLoaderVersion || entry.minLoaderVersion
  const conflicts = rawSource === 'registry' ? (compat?.conflicts ?? []) : (compat?.conflicts ?? entry.conflicts)

  const installedIds = new Set<string>()
  for (const lp of snapshot.localPlugins) {
    if (lp.pluginId) installedIds.add(lp.pluginId.toLowerCase())
  }
  for (const id of Object.keys(snapshot.receipts)) {
    installedIds.add(id.toLowerCase())
  }

  const reasons: string[] = []

  if (minLoader && snapshot.host.loaderVersion && !satisfiesSimpleRange(snapshot.host.loaderVersion, minLoader)) {
    reasons.push(tf(lang, 'compatHostMismatch', { required: minLoader, current: snapshot.host.loaderVersion }))
  }
  if (compat?.abiVersion && snapshot.host.pluginAbiVersion && compat.abiVersion !== snapshot.host.pluginAbiVersion) {
    reasons.push(`ABI v${compat.abiVersion} != v${snapshot.host.pluginAbiVersion}`)
  }
  for (const c of conflicts) {
    if (!c.id || c.id.toLowerCase() === entry.id.toLowerCase()) continue
    if (installedIds.has(c.id.toLowerCase())) {
      reasons.push(tf(lang, 'compatPluginConflict', { target: c.id, reason: c.reason || '' }))
    }
  }

  const hasConflict = compat?.status === 'conflict' || reasons.length > 0
  const hasFormalRegistryVerdict =
    rawSource === 'registry' && (compat?.status === 'compatible' || compat?.status === 'conflict')
  const hasFormalManifestCompat = Boolean(
    minLoader ||
      compat?.abiVersion ||
      conflicts.length > 0 ||
      compat?.status === 'compatible' ||
      compat?.status === 'conflict',
  )
  const isDiscoveredOrSupplemental =
    entry.primaryTier === 'github-discovered' || entry.unreviewed || entry.reviewStatus === 'unreviewed'
  const isUndeclaredOrSupplemental =
    !hasConflict && !hasFormalRegistryVerdict && (!hasFormalManifestCompat || isDiscoveredOrSupplemental)

  const localizedNote = compat?.localizedNotes
    ? pickLocalizedText(compat.note || '', compat.localizedNotes, lang)
    : ''
  let detail = reasons.join('; ')
  if (!detail && localizedNote) {
    detail = localizedNote
  }
  if (!detail && compat?.note) {
    detail = compat.note
  }
  if (!detail) {
    if (hasConflict && conflicts.length > 0) {
      detail = conflicts.map((c) => (c.reason ? `${c.id}: ${c.reason}` : c.id)).join('; ')
    } else if (isUndeclaredOrSupplemental) {
      detail = t(lang, 'compatUndeclaredDefault')
    } else {
      detail =
        rawSource === 'registry'
          ? t(lang, 'compatDefaultNoConflict')
          : t(lang, 'compatFallbackManifestDefault')
    }
  }

  const source: EntryCompatibilityVerdict['source'] =
    isUndeclaredOrSupplemental && !hasFormalManifestCompat ? 'supplemental' : rawSource
  const status: EntryCompatibilityVerdict['status'] = hasConflict
    ? 'conflict'
    : !hasFormalRegistryVerdict && !hasFormalManifestCompat
      ? 'unknown'
      : 'compatible'

  return {
    status,
    source,
    tooltip:
      source === 'registry'
        ? tf(lang, 'compatBasisRegistry', { detail })
        : source === 'supplemental'
          ? tf(lang, 'compatBasisSupplemental', { detail })
          : tf(lang, 'compatBasisManifest', { detail }),
  }
}

export function findCatalogMatchForReceipt(
  receipt: InstallReceipt,
  catalog: CatalogEntry[],
): CatalogEntry | undefined {
  if (!receipt.packageId) return undefined
  const recRepo = normalizeRepoFullName(receipt.repoFullName || receipt.repositoryUrl)
  if (recRepo) {
    const exact = catalog.find(
      (c) => c.id === receipt.packageId && normalizeRepoFullName(c.repoFullName || c.repositoryUrl) === recRepo,
    )
    if (exact) return exact
  }
  return catalog.find((c) => c.id === receipt.packageId)
}

export type LocalOriginState =
  | 'managed-same-origin'
  | 'managed-cross-origin'
  | 'unmanaged-origin-known'
  | 'unmanaged-cross-origin'
  | 'unmanaged-origin-unknown'

export function resolveLocalOriginState(
  lp: LocalPluginInfo | undefined,
  matchedEntry: CatalogEntry | undefined,
  receipt: InstallReceipt | undefined,
): LocalOriginState {
  if (receipt) {
    return matchedEntry && !matchesInstalledReceipt(matchedEntry, receipt)
      ? 'managed-cross-origin'
      : 'managed-same-origin'
  }
  if (matchedEntry?.id === 'gakuloader.core') {
    return 'managed-same-origin'
  }
  if (lp?.runtimeRepositoryUrl && matchedEntry) {
    return sameRepoIdentity('', lp.runtimeRepositoryUrl, matchedEntry.repoFullName, matchedEntry.repositoryUrl)
      ? 'unmanaged-origin-known'
      : 'unmanaged-cross-origin'
  }
  return 'unmanaged-origin-unknown'
}

export function findCatalogMatchForLocal(
  lp: LocalPluginInfo,
  catalog: CatalogEntry[],
  receipt?: InstallReceipt,
): CatalogEntry | undefined {
  if (receipt) {
    const byRec = findCatalogMatchForReceipt(receipt, catalog)
    if (byRec) return byRec
  }
  if (lp.pluginId) {
    if (lp.runtimeRepositoryUrl) {
      const runtimeExact = catalog.find(
        (c) => c.id === lp.pluginId && sameRepoIdentity(c.repoFullName, c.repositoryUrl, '', lp.runtimeRepositoryUrl),
      )
      if (runtimeExact) return runtimeExact
    }
    const recRepo = normalizeRepoFullName(receipt?.repoFullName || receipt?.repositoryUrl)
    if (recRepo) {
      const exact = catalog.find(
        (c) => c.id === lp.pluginId && sameRepoIdentity(c.repoFullName, c.repositoryUrl, receipt?.repoFullName, receipt?.repositoryUrl),
      )
      if (exact) return exact
    }
    const byId = catalog.filter((c) => c.id === lp.pluginId)
    if (byId.length > 0) {
      const rank: Record<string, number> = {
        official: 0,
        curated: 1,
        'custom-feed': 2,
        'github-discovered': 3,
        'local-manual': 4,
      }
      return [...byId].sort((a, b) => (rank[a.primaryTier] ?? 9) - (rank[b.primaryTier] ?? 9))[0]
    }
    return undefined
  }
  // Disabled plugins and companion DLLs can lack a runtime ID. A unique entry DLL identifies the catalog candidate.
  if (lp.dllFilename) {
    const dllLower = lp.dllFilename.toLowerCase()
    const matches = catalog.filter((c) => c.entryDll?.toLowerCase() === dllLower)
    if (matches.length === 1) return matches[0]
  }
  return undefined
}

export interface CatalogEntryLocalMatch {
  receipt?: InstallReceipt
  localPlugin?: LocalPluginInfo
  isSameRepoInstalled: boolean
  isUnmanagedLocalMatch: boolean
  hasConflictingInstall: boolean
  installedVersion: string
  installedRevision?: number | null
}

export function resolvePackageAction(
  local: Omit<CatalogEntryLocalMatch, 'receipt' | 'localPlugin'>,
  candidate: ReleaseAssetInfo | undefined,
  allowDowngrade = false,
) {
  if (!candidate) return undefined
  if (local.hasConflictingInstall) return 'replaceBtn'
  if (!local.isSameRepoInstalled && !local.isUnmanagedLocalMatch) return 'installBtn'

  const order = comparePackageVersion(
    local.installedVersion, local.installedRevision, candidate.version, candidate.revision,
  )
  if (order > 0) return allowDowngrade ? 'downgradeBtn' : undefined
  if (order < 0) return local.isUnmanagedLocalMatch ? 'takeoverUpdateBtn' : 'updateBtn'
  return local.isUnmanagedLocalMatch ? 'takeoverBtn' : undefined
}

export function findLocalMatchForCatalogEntry(
  entry: CatalogEntry,
  snapshot: MarketSnapshot,
): CatalogEntryLocalMatch {
  const receipt = snapshot.receipts[entry.id]
  const entryKey = getEntryKey(entry)

  if (entry.id === 'gakuloader.core') {
    const sameRepo = !receipt || matchesInstalledReceipt(entry, receipt)
    const version = snapshot.host.loaderVersion || receipt?.version || ''
    return {
      receipt,
      isSameRepoInstalled: sameRepo,
      isUnmanagedLocalMatch: false,
      hasConflictingInstall: Boolean(receipt && !matchesInstalledReceipt(entry, receipt)),
      installedVersion: version,
      installedRevision: receipt?.version === version ? receipt.revision : undefined,
    }
  }

  if (receipt) {
    const matchedReceiptLp = snapshot.localPlugins.find((lp) => lp.pluginId === entry.id) ??
      snapshot.localPlugins.find((lp) => entry.entryDll && lp.dllFilename.toLowerCase() === entry.entryDll.toLowerCase())
    const sameRepo = matchesInstalledReceipt(entry, receipt)
    const installedVersion = matchedReceiptLp?.version || matchedReceiptLp?.peFileVersion || receipt.version
    return {
      receipt,
      localPlugin: matchedReceiptLp,
      isSameRepoInstalled: sameRepo,
      isUnmanagedLocalMatch: false,
      hasConflictingInstall: !sameRepo,
      installedVersion,
      installedRevision: matchedReceiptLp?.revision ?? (installedVersion === receipt.version ? receipt.revision : undefined),
    }
  }

  let matchedLocal: LocalPluginInfo | undefined
  let conflictLocal: LocalPluginInfo | undefined
  for (const lp of snapshot.localPlugins) {
    const matchedEntry = findCatalogMatchForLocal(lp, snapshot.catalog)
    if (matchedEntry && getEntryKey(matchedEntry) === entryKey) {
      matchedLocal = lp
      break
    }
    if (
      (lp.pluginId && lp.pluginId === entry.id) ||
      (entry.entryDll && lp.dllFilename.toLowerCase() === entry.entryDll.toLowerCase())
    ) {
      conflictLocal = lp
    }
  }

  if (matchedLocal) {
    const originState = resolveLocalOriginState(matchedLocal, entry, undefined)
    const isCross = originState === 'unmanaged-cross-origin'
    return {
      localPlugin: matchedLocal,
      isSameRepoInstalled: false,
      isUnmanagedLocalMatch: !isCross,
      hasConflictingInstall: isCross,
      installedVersion: matchedLocal.version || matchedLocal.peFileVersion || '',
      installedRevision: matchedLocal.revision,
    }
  }

  return {
    localPlugin: conflictLocal,
    isSameRepoInstalled: false,
    isUnmanagedLocalMatch: false,
    hasConflictingInstall: Boolean(conflictLocal),
    installedVersion: conflictLocal ? conflictLocal.version || conflictLocal.peFileVersion || '' : '',
    installedRevision: conflictLocal?.revision,
  }
}
