import { pickLocalizedText, t } from '@/i18n'
import type { CatalogEntry, CatalogSortMode, InstallReceipt, UiLanguage } from '@/protocol'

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
