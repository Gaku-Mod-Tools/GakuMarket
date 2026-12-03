import * as React from 'react'
import { RiDeleteBinLine, RiDownload2Fill, RiLoader4Fill, RiRefreshFill } from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { ConfirmDialog } from '@/components/ui/confirm-dialog'
import { Switch } from '@/components/ui/switch'
import { t, tf } from '@/i18n'
import { findCatalogMatchForLocal } from '@/lib/catalogUtils'
import type { MarketSnapshot, UiLanguage } from '@/protocol'
import { marketStore } from '@/store'
import { ChannelReviewBadges } from './TrustBadge'

interface PendingUninstallTarget {
  packageId: string
  dllFilename: string
  displayName: string
}

function formatAutoStageStatus(lang: UiLanguage, status: string): string {
  if (status === 'applied') return t(lang, 'statusApplied')
  if (status === 'staged') return t(lang, 'stagedBadge')
  if (status === 'failed') return t(lang, 'statusFailed')
  return status
}

export function InstalledView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const loaderEntry = snapshot.catalog.find((c) => c.id === 'gakuloader.core')
  const latestLoaderVer = loaderEntry?.releases[0]?.version
  const loaderHasUpdate = Boolean(latestLoaderVer && latestLoaderVer !== snapshot.host.loaderVersion)

  const [pendingUninstall, setPendingUninstall] = React.useState<PendingUninstallTarget | null>(null)

  return (
    <div className="space-y-4">
      {/* Loader Version Card */}
      <Card data-testid="loader-core-card">
        <CardHeader className="py-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="text-gaku-md">
              {t(lang, 'loaderCoreCardTitle')}
              <span className="font-mono tabular-nums">v{snapshot.host.loaderVersion}</span>
            </CardTitle>
            <div className="flex items-center gap-2">
              {loaderHasUpdate && (
                <Badge variant="outline" data-testid="loader-update-badge">
                  {t(lang, 'updateAvailableBadge')}: v{latestLoaderVer}
                </Badge>
              )}
              <Button
                type="button"
                size="sm"
                disabled={!loaderHasUpdate || snapshot.busy.active}
                onClick={() => void marketStore.executeInstall('gakuloader.core')}
                data-testid="stage-loader-update-btn"
              >
                <RiDownload2Fill className="size-3.5" />
                {t(lang, 'updateBtn')}
              </Button>
            </div>
          </div>
        </CardHeader>
      </Card>

      {/* Auto-Cache Card */}
      <Card data-testid="magpie-autostage-card">
        <CardHeader className="py-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="text-gaku-md">{t(lang, 'autoStageTitle')}</CardTitle>
            <Switch
              aria-label={t(lang, 'autoStageTitle')}
              checked={snapshot.settings.autoStageOfficial}
              onCheckedChange={(checked) => void marketStore.updateSettings({ autoStageOfficial: checked })}
              data-testid="toggle-autostage"
            />
          </div>
        </CardHeader>
        {snapshot.autoStageHistory.length > 0 && (
          <CardContent className="space-y-1 pt-0">
            {snapshot.autoStageHistory.slice(0, 5).map((h, i) => (
              <div
                key={`${h.txId}-${i}`}
                className="flex items-center justify-between rounded bg-muted/40 px-2.5 py-1 font-mono text-gaku-micro"
              >
                <span>
                  {h.packageId}: {h.fromVersion} → {h.toVersion}
                </span>
                <Badge variant={h.status === 'failed' ? 'destructive' : 'success'}>
                  {formatAutoStageStatus(lang, h.status)}
                </Badge>
              </div>
            ))}
          </CardContent>
        )}
      </Card>

      {/* Installed Plugins & Updates */}
      <Alert variant="info">
        <AlertDescription className="text-gaku-xs">{t(lang, 'userDataNotice')}</AlertDescription>
      </Alert>

      <div className="space-y-2">
        <div className="flex items-center justify-end">
          <Button
            type="button"
            variant="outline"
            size="sm"
            disabled={snapshot.busy.active}
            onClick={() => void marketStore.refreshCatalog(false)}
            data-testid="check-updates-btn"
          >
            {snapshot.busy.active ? <RiLoader4Fill className="size-3.5 animate-spin" /> : <RiRefreshFill className="size-3.5" />}
            {t(lang, 'checkUpdatesBtn')}
          </Button>
        </div>

        <div className="divide-y rounded-md border bg-card text-card-foreground" data-testid="installed-plugins-list">
          {snapshot.localPlugins.length === 0 ? (
            <div className="px-3.5 py-4 text-center text-gaku-xs text-muted-foreground">
              {t(lang, 'noInstalledPlugins')}
            </div>
          ) : (
            snapshot.localPlugins.map((lp) => {
              const rec = lp.receipt ?? snapshot.receipts[lp.pluginId]
              const matchedEntry = findCatalogMatchForLocal(lp, snapshot.catalog, rec)
              const displayName = lp.name || lp.dllFilename
              const targetId = lp.pluginId || lp.dllFilename
              const installedVer = lp.version || rec?.version || ''
              const latestVer = matchedEntry?.releases[0]?.version
              const hasUpdate = Boolean(matchedEntry && latestVer && installedVer && latestVer !== installedVer)
              const staged = snapshot.stagedOperations.some((s) => s.packageId === lp.pluginId)
              const canUninstall = lp.pluginId !== 'gakuloader.core' && !lp.isAuxiliary

              return (
                <div key={lp.dllFilename} className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5">
                  <div className="min-w-0 flex-1 space-y-0.5">
                    <div className="flex flex-wrap items-center gap-1.5">
                      <span className="font-semibold">{displayName}</span>
                      {matchedEntry ? (
                        <ChannelReviewBadges
                          channel={matchedEntry.distributionChannel}
                          reviewStatus={matchedEntry.reviewStatus}
                          entry={matchedEntry}
                          snapshot={snapshot}
                          lang={lang}
                          testIdSuffix={`installed-${targetId}`}
                        />
                      ) : (
                        <ChannelReviewBadges
                          channel={rec?.originTier === 'official' ? 'community' : 'author'}
                          reviewStatus={
                            rec?.originTier === 'official' || rec?.originTier === 'curated' ? 'reviewed' : 'unreviewed'
                          }
                          lang={lang}
                          testIdSuffix={`installed-${targetId}`}
                        />
                      )}
                    </div>
                    <div className="flex flex-wrap items-center gap-1.5 text-gaku-xs text-muted-foreground">
                      <span className="font-mono tabular-nums">
                        v{installedVer || '?'} · {lp.dllFilename}
                      </span>
                      {staged ? (
                        <Badge variant="default" data-testid={`installed-staged-badge-${targetId}`}>
                          {t(lang, 'stagedBadge')}
                        </Badge>
                      ) : hasUpdate ? (
                        <Badge variant="outline" data-testid={`installed-update-badge-${targetId}`}>
                          {t(lang, 'updateAvailableBadge')}
                        </Badge>
                      ) : null}
                    </div>
                    {rec && (
                      <div className="text-gaku-micro text-muted-foreground">
                        {t(lang, 'originLabel')}:{' '}
                        <span className="font-mono">{rec.repoFullName || rec.originFeedId}</span> ·{' '}
                        {tf(lang, 'ownedFileCount', { count: rec.ownedFiles.length })}
                      </div>
                    )}
                  </div>

                  <div className="flex items-center gap-2">
                    {hasUpdate && matchedEntry && (
                      <Button
                        type="button"
                        size="sm"
                        disabled={snapshot.busy.active}
                        onClick={() =>
                          void marketStore.executeInstall(matchedEntry.id, {
                            repoFullName: matchedEntry.repoFullName,
                          })
                        }
                        data-testid={`installed-update-btn-${targetId}`}
                      >
                        <RiDownload2Fill className="size-3.5" />
                        {t(lang, 'updateBtn')}
                      </Button>
                    )}
                    {canUninstall && (
                      <Button
                        type="button"
                        variant="outline"
                        size="sm"
                        onClick={() =>
                          setPendingUninstall({
                            packageId: targetId,
                            dllFilename: lp.dllFilename,
                            displayName,
                          })
                        }
                        data-testid={`uninstall-btn-${targetId}`}
                      >
                        <RiDeleteBinLine className="size-3.5" />
                        {t(lang, 'uninstallBtn')}
                      </Button>
                    )}
                  </div>
                </div>
              )
            })
          )}
        </div>
      </div>

      <ConfirmDialog
        open={pendingUninstall !== null}
        onOpenChange={(open) => {
          if (!open) setPendingUninstall(null)
        }}
        title={pendingUninstall ? tf(lang, 'confirmUninstallTitle', { target: pendingUninstall.displayName }) : ''}
        description={t(lang, 'confirmUninstallDesc')}
        confirmLabel={t(lang, 'uninstallBtn')}
        cancelLabel={t(lang, 'cancelStagedBtn')}
        onConfirm={() => {
          if (pendingUninstall) {
            void marketStore.uninstall(pendingUninstall.packageId, pendingUninstall.dllFilename)
          }
        }}
        dialogTestId="confirm-uninstall-dialog"
        confirmTestId="confirm-uninstall-btn"
        cancelTestId="cancel-uninstall-btn"
      />
    </div>
  )
}
