import * as React from 'react'
import {
  RiAlertFill,
  RiDownload2Fill,
  RiGithubFill,
  RiLoader4Fill,
  RiRefreshFill,
  RiSearchLine,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardTitle } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { pickLocalizedText, t } from '@/i18n'
import {
  compareSemVer,
  findLocalMatchForCatalogEntry,
  formatCardVersion,
  formatVersionWithRevision,
  getEntryKey,
  getMaintainerDisplay,
  hasPackageUpdate,
  parseGakuDerivedRevision,
  selectCandidateRelease,
  sortCatalogEntries,
} from '@/lib/catalogUtils'
import type { CatalogEntry, CatalogSortMode, DistributionChannel, MarketSnapshot } from '@/protocol'
import { marketStore } from '@/store'
import { isDarkAppearanceTheme, PluginIcon } from './PluginIcon'
import { ChannelReviewBadges } from './TrustBadge'

export function DiscoverView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const [query, setQuery] = React.useState('')
  const [channelFilter, setChannelFilter] = React.useState<'all' | DistributionChannel>('all')
  const [sortMode, setSortMode] = React.useState<CatalogSortMode>('recent-updated')

  const filtered = React.useMemo(() => {
    const q = query.trim().toLowerCase()
    const rt = snapshot.settings.resultTypes ?? {
      reviewed: true,
      unreviewedPlugin: snapshot.settings.includeGithubDiscovered,
      potentialCompatible: snapshot.settings.includeGithubDiscovered,
      otherMod: false,
    }
    const matched = snapshot.catalog.filter((entry) => {
      const isUnreviewed = entry.reviewStatus === 'unreviewed' || entry.unreviewed
      const cat = entry.resultCategory ?? (isUnreviewed ? 'unreviewed-plugin' : 'reviewed')
      if (cat === 'reviewed' && !rt.reviewed) return false
      if (cat === 'unreviewed-plugin' && !rt.unreviewedPlugin) return false
      if (cat === 'potential-compatible' && !rt.potentialCompatible) return false
      if (cat === 'other-mod' && !rt.otherMod) return false
      if (channelFilter !== 'all' && entry.distributionChannel !== channelFilter) return false
      if (!q) return true
      const name = pickLocalizedText(entry.name, entry.localizedNames, lang).toLowerCase()
      const sum = pickLocalizedText(entry.summary, entry.localizedSummaries, lang).toLowerCase()
      return (
        entry.id.toLowerCase().includes(q) ||
        (entry.repoFullName ?? '').toLowerCase().includes(q) ||
        name.includes(q) ||
        sum.includes(q) ||
        entry.authors.some((a) => a.toLowerCase().includes(q)) ||
        (entry.maintainers ?? []).some((m) => m.toLowerCase().includes(q))
      )
    })
    return sortCatalogEntries(matched, sortMode, lang)
  }, [
    snapshot.catalog,
    snapshot.settings.includeGithubDiscovered,
    snapshot.settings.resultTypes,
    channelFilter,
    sortMode,
    query,
    lang,
  ])

  const idCounts = React.useMemo(() => {
    const counts = new Map<string, number>()
    for (const entry of filtered) {
      counts.set(entry.id, (counts.get(entry.id) ?? 0) + 1)
    }
    return counts
  }, [filtered])

  const hasUnreviewedEntries = filtered.some((e) => e.reviewStatus === 'unreviewed' || e.unreviewed)

  return (
    <div className="space-y-4">
      {/* Toolbar */}
      <div className="flex flex-wrap items-center gap-2">
        <div className="relative min-w-[220px] flex-1">
          <RiSearchLine className="pointer-events-none absolute left-2.5 top-2.5 size-4 text-muted-foreground" />
          <Input
            aria-label={t(lang, 'searchPlaceholder')}
            className="pl-8"
            placeholder={t(lang, 'searchPlaceholder')}
            value={query}
            onChange={(e) => setQuery(e.target.value)}
            data-testid="discover-search"
          />
        </div>

        <Select
          value={channelFilter}
          onValueChange={(v) => setChannelFilter(v as 'all' | DistributionChannel)}
          items={{
            all: t(lang, 'allChannels'),
            community: t(lang, 'channelCommunity'),
            author: t(lang, 'channelAuthor'),
          }}
        >
          <SelectTrigger aria-label={t(lang, 'filterChannelAria')} data-testid="filter-channel">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            <SelectItem value="all">{t(lang, 'allChannels')}</SelectItem>
            <SelectItem value="community">{t(lang, 'channelCommunity')}</SelectItem>
            <SelectItem value="author">{t(lang, 'channelAuthor')}</SelectItem>
          </SelectContent>
        </Select>

        <Select
          value={sortMode}
          onValueChange={(v) => setSortMode(v as CatalogSortMode)}
          items={{
            'recent-updated': t(lang, 'sortRecentUpdated'),
            'newest-added': t(lang, 'sortNewestAdded'),
            name: t(lang, 'sortByName'),
          }}
        >
          <SelectTrigger aria-label={t(lang, 'sortAria')} data-testid="sort-select">
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            <SelectItem value="recent-updated">{t(lang, 'sortRecentUpdated')}</SelectItem>
            <SelectItem value="newest-added">{t(lang, 'sortNewestAdded')}</SelectItem>
            <SelectItem value="name">{t(lang, 'sortByName')}</SelectItem>
          </SelectContent>
        </Select>

        <Button
          type="button"
          variant="outline"
          disabled={snapshot.busy.active}
          onClick={() => void marketStore.refreshCatalog(false)}
          data-testid="refresh-catalog-btn"
        >
          {snapshot.busy.active ? <RiLoader4Fill className="size-4 animate-spin" /> : <RiRefreshFill className="size-4" />}
          {t(lang, 'refreshCatalog')}
        </Button>

        <Button
          type="button"
          variant="secondary"
          disabled={snapshot.busy.active}
          onClick={() => void marketStore.refreshCatalog(true)}
          data-testid="live-github-scan-btn"
        >
          <RiGithubFill className="size-4" />
          {t(lang, 'liveGithubScan')}
        </Button>
      </div>

      {/* Snapshot freshness */}
      <div className="flex flex-wrap items-center justify-between gap-2 text-gaku-xs text-muted-foreground">
        <div className="flex items-center gap-2">
          <span>
            {t(lang, 'snapshotFresh')}: {snapshot.discovery.snapshotGeneratedAtUtc || '-'}
          </span>
          {snapshot.discovery.snapshotStale && (
            <Badge variant="warning" data-testid="snapshot-stale-badge">
              {t(lang, 'snapshotStale')}
            </Badge>
          )}
        </div>
      </div>

      {hasUnreviewedEntries && (
        <Alert variant="warning" data-testid="unreviewed-warning-banner">
          <RiAlertFill className="mt-0.5 size-4 shrink-0" />
          <AlertDescription className="text-gaku-xs">{t(lang, 'unreviewedBanner')}</AlertDescription>
        </Alert>
      )}

      {/* Catalog Grid */}
      <div className="grid gap-3 md:grid-cols-2">
        {filtered.map((entry: CatalogEntry) => {
          const entryKey = getEntryKey(entry)
          const hasDupId = (idCounts.get(entry.id) ?? 0) > 1
          const testIdSuffix = hasDupId ? entryKey : entry.id

          const localMatch = findLocalMatchForCatalogEntry(entry, snapshot)
          const isSameRepoInstalled = localMatch.isSameRepoInstalled
          const isUnmanagedLocal = localMatch.isUnmanagedLocalMatch
          const hasConflictingInstall = localMatch.hasConflictingInstall
          const pref = snapshot.packagePrefs[entry.id]
          const channel = pref?.channel ?? snapshot.settings.defaultChannel
          const candidateRelease = selectCandidateRelease(entry, channel, pref?.pinnedVersion)
          const installedVersion = localMatch.installedVersion
          const installedRevision = localMatch.installedRevision
          const hasUpdate =
            hasPackageUpdate({
              sameOrigin: isSameRepoInstalled || isUnmanagedLocal,
              currentVersion: installedVersion,
              currentRevision: installedRevision,
              candidateVersion: candidateRelease?.version,
              candidateRevision: candidateRelease?.revision,
            }) ||
            Boolean(
              isUnmanagedLocal &&
                candidateRelease &&
                installedRevision == null &&
                parseGakuDerivedRevision(candidateRelease.version) !== null &&
                parseGakuDerivedRevision(installedVersion) === null,
            )
          const isForkEntry = entry.upstream?.relationship?.toLowerCase() === 'fork'
          const displayVersion = formatCardVersion(entry, snapshot.catalog)
          const showRevZero = Boolean(
            hasUpdate &&
              candidateRelease &&
              installedVersion &&
              compareSemVer(installedVersion, candidateRelease.version) === 0,
          )
          const versionLabel = displayVersion
            ? isForkEntry
              ? `v${displayVersion}`
              : formatVersionWithRevision(displayVersion, candidateRelease?.revision ?? entry.revision, {
                  showZero: showRevZero,
                })
            : ''
          const staged = snapshot.stagedOperations.some((s) => s.packageId === entry.id)
          const displayName = pickLocalizedText(entry.name, entry.localizedNames, lang)
          const displaySummary = pickLocalizedText(entry.summary, entry.localizedSummaries, lang)
          const maintainer = getMaintainerDisplay(entry, lang)
          const isDarkTheme = isDarkAppearanceTheme(snapshot.appearance.theme)

          return (
            <Card
              key={entryKey}
              data-testid={`catalog-card-${testIdSuffix}`}
              data-entry-key={entryKey}
              className="flex flex-col justify-between p-4"
            >
              <div>
                <div className="flex items-start justify-between gap-3">
                  <div className="flex min-w-0 flex-1 items-start gap-3">
                    <PluginIcon
                      entry={entry}
                      isDarkTheme={isDarkTheme}
                      testId={`card-icon-${testIdSuffix}`}
                    />
                    <div className="min-w-0 flex-1">
                      <CardTitle className="truncate text-gaku-md">{displayName}</CardTitle>
                      <div
                        className="mt-1 flex flex-wrap items-center gap-1.5"
                        data-testid={`card-maintainer-${testIdSuffix}`}
                      >
                        {entry.distributionChannel !== 'community' && maintainer && (
                          <span className="truncate text-gaku-xs text-muted-foreground">
                            {maintainer}
                          </span>
                        )}
                        <ChannelReviewBadges
                          channel={entry.distributionChannel}
                          reviewStatus={entry.reviewStatus}
                          entry={entry}
                          snapshot={snapshot}
                          lang={lang}
                          testIdSuffix={testIdSuffix}
                        />
                        {entry.kind === 'component' && (
                          <Badge variant="secondary" data-testid={`kind-badge-${testIdSuffix}`}>
                            {t(lang, 'componentBadge')}
                          </Badge>
                        )}
                      </div>
                    </div>
                  </div>

                  <div className="flex shrink-0 items-center gap-1.5">
                    <Button
                      type="button"
                      variant="outline"
                      size="sm"
                      onClick={() => void marketStore.openDetail(entry.id, entry.repoFullName)}
                      data-testid={`detail-btn-${testIdSuffix}`}
                    >
                      {t(lang, 'detailsBtn')}
                    </Button>
                    <Button
                      type="button"
                      size="sm"
                      disabled={!entry.hasRelease}
                      onClick={() => {
                        void marketStore.openDetail(entry.id, entry.repoFullName)
                        void marketStore.planInstall(entry.id, { repoFullName: entry.repoFullName })
                      }}
                      data-testid={`install-btn-${testIdSuffix}`}
                    >
                      <RiDownload2Fill className="size-3.5" />
                      {isSameRepoInstalled
                        ? t(lang, 'updateBtn')
                        : hasConflictingInstall
                          ? t(lang, 'replaceBtn')
                          : isUnmanagedLocal
                            ? hasUpdate
                              ? t(lang, 'takeoverUpdateBtn')
                              : t(lang, 'takeoverBtn')
                            : t(lang, 'installBtn')}
                    </Button>
                  </div>
                </div>

                <p className="mt-2.5 line-clamp-2 text-gaku-xs leading-relaxed text-muted-foreground">
                  {displaySummary}
                </p>
              </div>

              <div className="mt-3 flex flex-wrap items-center justify-between gap-2">
                <div className="flex flex-wrap items-center gap-1.5">
                  {versionLabel && (
                    <span
                      className="font-mono text-gaku-micro tabular-nums text-muted-foreground"
                      data-testid={`card-version-${testIdSuffix}`}
                    >
                      {versionLabel}
                    </span>
                  )}
                  {hasUpdate && !(staged && isSameRepoInstalled) && (
                    <Badge variant="outline" data-testid={`update-badge-${testIdSuffix}`}>
                      {t(lang, 'updateAvailableBadge')}
                    </Badge>
                  )}
                </div>
                <div className="flex flex-wrap items-center gap-1">
                  {!entry.hasRelease && (
                    <Badge
                      variant="outline"
                      className="text-muted-foreground"
                      title={t(lang, 'noReleaseTooltip')}
                      data-testid={`no-release-${testIdSuffix}`}
                    >
                      {t(lang, 'noReleaseBadge')}
                    </Badge>
                  )}
                  {staged && (isSameRepoInstalled || isUnmanagedLocal) ? (
                    <Badge variant="default">{t(lang, 'stagedBadge')}</Badge>
                  ) : isUnmanagedLocal && !hasUpdate ? (
                    <Badge variant="outline" data-testid={`local-installed-${testIdSuffix}`}>
                      {t(lang, 'localInstalledBadge')}
                    </Badge>
                  ) : !hasUpdate && isSameRepoInstalled ? (
                    <Badge variant="success">{t(lang, 'installedBadge')}</Badge>
                  ) : null}
                </div>
              </div>
            </Card>
          )
        })}
      </div>
    </div>
  )
}
