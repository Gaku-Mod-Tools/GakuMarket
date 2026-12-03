import { pickLocalizedText, t, tf } from '@/i18n'
import type {
  CatalogEntry,
  CatalogSortMode,
  InstallReceipt,
  LocalPluginInfo,
  MarketSnapshot,
  UiLanguage,
} from '@/protocol'

export function normalizeRepoFullName(repoOrUrl?: string): string {
  if (!repoOrUrl) return ''
  const trimmed = repoOrUrl.trim()
  if (!trimmed) return ''
  const ghPrefix = 'https://github.com/'
  if (trimmed.toLowerCase().startsWith(ghPrefix)) {
    const rest = trimmed.slice(ghPrefix.length)
    const parts = rest.split(/[/?#]/).filter(Boolean)
    if (parts.length >= 2) {
      return `${parts[0]}/${parts[1]}`.toLowerCase()
    }
    return ''
  }
  return trimmed.toLowerCase()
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

export function formatCardVersion(entry: CatalogEntry, catalog: CatalogEntry[]): string {
  const raw = entry.releases[0]?.version || entry.version || ''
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
    return recRepo === entRepo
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

function parseSemVerCore(ver?: string): [number, number, number] | null {
  if (!ver) return null
  const clean = ver.trim().replace(/^v/i, '').split(/[+-]/)[0]
  const parts = clean.split('.')
  if (parts.length < 2) return null
  const nums = [Number(parts[0]), Number(parts[1]), Number(parts[2] ?? '0')]
  if (nums.some((n) => !Number.isInteger(n) || n < 0)) return null
  return [nums[0], nums[1], nums[2]]
}

function compareSemVerCore(a: [number, number, number], b: [number, number, number]): number {
  for (let i = 0; i < 3; i++) {
    if (a[i] !== b[i]) return a[i] > b[i] ? 1 : -1
  }
  return 0
}

function satisfiesSimpleRange(version: string, range?: string): boolean {
  if (!range || range.trim() === '' || range.trim() === '*') return true
  const cur = parseSemVerCore(version)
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
      const target = parseSemVerCore(m[2])
      if (!target) continue
      const cmp = compareSemVerCore(cur, target)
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
  status: 'compatible' | 'conflict'
  source: 'registry' | 'manifest'
  tooltip: string
}

export function resolveEntryCompatibility(
  entry: CatalogEntry,
  snapshot: MarketSnapshot,
  lang: UiLanguage,
): EntryCompatibilityVerdict {
  const compat = entry.compatibility
  const source: 'registry' | 'manifest' = compat?.source === 'registry' ? 'registry' : 'manifest'
  const minLoader = compat?.minLoaderVersion || entry.minLoaderVersion
  const conflicts = source === 'registry' ? (compat?.conflicts ?? []) : (compat?.conflicts ?? entry.conflicts)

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
  let detail = reasons.join('; ')
  if (!detail && compat?.localizedNotes) {
    detail = pickLocalizedText(compat.note || '', compat.localizedNotes, lang)
  }
  if (!detail && compat?.note) {
    detail = compat.note
  }
  if (!detail) {
    if (hasConflict && conflicts.length > 0) {
      detail = conflicts.map((c) => (c.reason ? `${c.id}: ${c.reason}` : c.id)).join('; ')
    } else {
      detail =
        source === 'registry'
          ? t(lang, 'compatDefaultNoConflict')
          : t(lang, 'compatFallbackManifestDefault')
    }
  }

  return {
    status: hasConflict ? 'conflict' : 'compatible',
    source,
    tooltip:
      source === 'registry'
        ? tf(lang, 'compatBasisRegistry', { detail })
        : tf(lang, 'compatBasisManifest', { detail }),
  }
}

export function findCatalogMatchForLocal(
  lp: LocalPluginInfo,
  catalog: CatalogEntry[],
  receipt?: InstallReceipt,
): CatalogEntry | undefined {
  if (!lp.pluginId) return undefined
  const recRepo = normalizeRepoFullName(receipt?.repoFullName || receipt?.repositoryUrl)
  if (recRepo) {
    const exact = catalog.find(
      (c) => c.id === lp.pluginId && normalizeRepoFullName(c.repoFullName || c.repositoryUrl) === recRepo,
    )
    if (exact) return exact
  }
  return catalog.find((c) => c.id === lp.pluginId)
}
