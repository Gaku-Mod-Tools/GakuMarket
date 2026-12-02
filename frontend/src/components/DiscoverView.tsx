import * as React from 'react'
import {
  RiAlertFill,
  RiDownload2Fill,
  RiEyeOffLine,
  RiGithubFill,
  RiInformationFill,
  RiLoader4Fill,
  RiRefreshFill,
  RiSearchLine,
  RiShieldCheckFill,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { pickLocalizedText, t } from '@/i18n'
import type { CatalogEntry, MarketSnapshot, TrustTier } from '@/protocol'
import { marketStore } from '@/store'
import { TrustBadge } from './TrustBadge'

export function DiscoverView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const [query, setQuery] = React.useState('')
  const [tierFilter, setTierFilter] = React.useState<'all' | TrustTier>('all')
  const [tagFilter, setTagFilter] = React.useState<string>('all')

  const allTags = React.useMemo(() => {
    const s = new Set<string>()
    for (const c of snapshot.catalog) {
      for (const tg of c.tags) s.add(tg)
    }
    return Array.from(s).sort()
  }, [snapshot.catalog])

  const filtered = React.useMemo(() => {
    const q = query.trim().toLowerCase()
    return snapshot.catalog.filter((entry) => {
      if (!snapshot.settings.includeGithubDiscovered && entry.primaryTier === 'github-discovered') {
        return false
      }
      if (tierFilter !== 'all' && entry.primaryTier !== tierFilter) return false
      if (tagFilter !== 'all' && !entry.tags.includes(tagFilter)) return false
      if (!q) return true
      const name = pickLocalizedText(entry.name, entry.localizedNames, lang).toLowerCase()
      const sum = pickLocalizedText(entry.summary, entry.localizedSummaries, lang).toLowerCase()
      return (
        entry.id.toLowerCase().includes(q) ||
        name.includes(q) ||
        sum.includes(q) ||
        entry.authors.some((a) => a.toLowerCase().includes(q)) ||
        (entry.maintainers ?? []).some((m) => m.toLowerCase().includes(q)) ||
        entry.tags.some((tg) => tg.toLowerCase().includes(q))
      )
    })
  }, [snapshot.catalog, snapshot.settings.includeGithubDiscovered, tierFilter, tagFilter, query, lang])

  const hasGithubEntries = snapshot.settings.includeGithubDiscovered &&
    filtered.some((e) => e.primaryTier === 'github-discovered')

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

        <select
          aria-label="Filter source tier"
          className="h-gaku-control rounded-md border border-input bg-background px-2.5 text-gaku-sm"
          value={tierFilter}
          onChange={(e) => setTierFilter(e.target.value as 'all' | TrustTier)}
          data-testid="filter-tier"
        >
          <option value="all">{t(lang, 'allSources')}</option>
          <option value="official">{t(lang, 'tierOfficial')}</option>
          <option value="curated">{t(lang, 'tierCurated')}</option>
          <option value="custom-feed">{t(lang, 'tierCustomFeed')}</option>
          <option value="github-discovered">{t(lang, 'tierGithubDiscovered')}</option>
        </select>

        <select
          aria-label="Filter tag"
          className="h-gaku-control rounded-md border border-input bg-background px-2.5 text-gaku-sm"
          value={tagFilter}
          onChange={(e) => setTagFilter(e.target.value)}
          data-testid="filter-tag"
        >
          <option value="all"># All Tags</option>
          {allTags.map((tg) => (
            <option key={tg} value={tg}>
              #{tg}
            </option>
          ))}
        </select>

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

      {/* Snapshot freshness & unreviewed notice */}
      <div className="flex flex-wrap items-center justify-between gap-2 text-gaku-xs text-muted-foreground">
        <div className="flex items-center gap-2">
          <span>
            {t(lang, 'snapshotFresh')}: {snapshot.discovery.snapshotGeneratedAtUtc || '—'}
          </span>
          {snapshot.discovery.snapshotStale && (
            <Badge variant="warning" data-testid="snapshot-stale-badge">
              {t(lang, 'snapshotStale')}
            </Badge>
          )}
        </div>
        <label className="flex cursor-pointer items-center gap-1.5">
          <input
            type="checkbox"
            checked={!snapshot.settings.includeGithubDiscovered}
            onChange={(e) => void marketStore.updateSettings({ includeGithubDiscovered: !e.target.checked })}
            data-testid="toggle-hide-unreviewed"
          />
          <RiEyeOffLine className="size-3.5" />
          <span>{t(lang, 'hideGithubDiscovered')}</span>
        </label>
      </div>

      {hasGithubEntries && (
        <Alert variant="warning" data-testid="unreviewed-warning-banner">
          <RiAlertFill className="mt-0.5 size-4 shrink-0" />
          <AlertDescription className="text-gaku-xs">{t(lang, 'unreviewedBanner')}</AlertDescription>
        </Alert>
      )}

      {/* Catalog Grid */}
      <div className="grid gap-3 md:grid-cols-2">
        {filtered.map((entry: CatalogEntry) => {
          const receipt = snapshot.receipts[entry.id]
          const isInstalled = Boolean(receipt) || (entry.id === 'gakuloader.core')
          const installedVersion = entry.id === 'gakuloader.core' ? snapshot.host.loaderVersion : receipt?.version
          const latestVersion = entry.releases[0]?.version
          const hasUpdate = Boolean(isInstalled && latestVersion && installedVersion && latestVersion !== installedVersion)
          const staged = snapshot.stagedOperations.some((s) => s.packageId === entry.id)
          const displayName = pickLocalizedText(entry.name, entry.localizedNames, lang)
          const displaySummary = pickLocalizedText(entry.summary, entry.localizedSummaries, lang)

          return (
            <Card key={entry.id} data-testid={`catalog-card-${entry.id}`} className="flex flex-col justify-between">
              <CardHeader className="pb-2">
                <div className="flex flex-wrap items-start justify-between gap-2">
                  <div className="min-w-0 flex-1">
                    <CardTitle className="flex flex-wrap items-center gap-1.5 text-gaku-md">
                      <span>{displayName}</span>
                      {entry.systemPlugin && (
                        <Badge variant="outline" className="text-gaku-micro">
                          <RiShieldCheckFill className="size-3" />
                          {t(lang, 'systemPluginBadge')}
                        </Badge>
                      )}
                    </CardTitle>
                    <div className="mt-0.5 font-mono text-gaku-micro text-muted-foreground">
                      {entry.id} {latestVersion ? `· v${latestVersion}` : ''}
                    </div>
                  </div>
                  <div className="flex flex-wrap items-center gap-1">
                    <TrustBadge tier={entry.primaryTier} lang={lang} />
                    {entry.unreviewed && (
                      <Badge variant="warning" data-testid={`unreviewed-badge-${entry.id}`}>
                        {t(lang, 'unreviewedBadge')}
                      </Badge>
                    )}
                    {isInstalled && (
                      <Badge variant={hasUpdate ? 'warning' : 'success'}>
                        {hasUpdate ? `${t(lang, 'updateAvailableBadge')} (${installedVersion} → ${latestVersion})` : `${t(lang, 'installedBadge')} ${installedVersion}`}
                      </Badge>
                    )}
                    {staged && <Badge variant="default">{t(lang, 'stagedBadge')}</Badge>}
                  </div>
                </div>
                <CardDescription className="pt-1 text-gaku-xs">{displaySummary}</CardDescription>
              </CardHeader>

              <CardContent className="space-y-2.5 pt-1">
                {entry.withdrawn.withdrawn && (
                  <Alert variant="destructive" className="py-2" data-testid={`withdrawn-alert-${entry.id}`}>
                    <RiAlertFill className="mt-0.5 size-4 shrink-0" />
                    <AlertDescription className="text-gaku-xs">
                      <div className="font-medium">{t(lang, 'withdrawnAlert')}</div>
                      <div>{entry.withdrawn.reason}</div>
                      {entry.withdrawn.replacementId && (
                        <div className="mt-0.5">
                          {t(lang, 'replacementLabel')}: <span className="font-mono">{entry.withdrawn.replacementId}</span>
                        </div>
                      )}
                    </AlertDescription>
                  </Alert>
                )}

                {!entry.hasRelease && (
                  <div
                    className="flex items-center gap-1.5 rounded border border-dashed px-2.5 py-1.5 text-gaku-xs text-muted-foreground"
                    title={t(lang, 'noReleaseTooltip')}
                    data-testid={`no-release-${entry.id}`}
                  >
                    <RiInformationFill className="size-3.5 shrink-0" />
                    <span>{t(lang, 'noReleaseBadge')}</span>
                  </div>
                )}

                <div className="flex flex-wrap items-center justify-between gap-2 pt-1">
                  <div className="flex flex-wrap gap-1">
                    {entry.tags.slice(0, 4).map((tg) => (
                      <span key={tg} className="rounded bg-muted px-1.5 py-0.5 text-gaku-micro text-muted-foreground">
                        #{tg}
                      </span>
                    ))}
                  </div>
                  <div className="flex items-center gap-1.5">
                    <Button
                      type="button"
                      variant="outline"
                      size="sm"
                      onClick={() => void marketStore.openDetail(entry.id)}
                      data-testid={`detail-btn-${entry.id}`}
                    >
                      {t(lang, 'detailsBtn')}
                    </Button>
                    <Button
                      type="button"
                      size="sm"
                      disabled={entry.withdrawn.withdrawn || !entry.hasRelease}
                      onClick={() => {
                        void marketStore.openDetail(entry.id)
                        void marketStore.planInstall(entry.id)
                      }}
                      data-testid={`install-btn-${entry.id}`}
                    >
                      <RiDownload2Fill className="size-3.5" />
                      {isInstalled ? t(lang, 'updateBtn') : t(lang, 'installBtn')}
                    </Button>
                  </div>
                </div>
              </CardContent>
            </Card>
          )
        })}
      </div>
    </div>
  )
}
