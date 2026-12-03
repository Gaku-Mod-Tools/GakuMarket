import * as React from 'react'
import {
  RiDeleteBinLine,
  RiDownload2Fill,
  RiRestartFill,
  RiShieldCheckFill,
  RiSparkling2Fill,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from '@/components/ui/card'
import { ConfirmDialog } from '@/components/ui/confirm-dialog'
import { t, tf } from '@/i18n'
import type { MarketSnapshot, StagedOperationSummary, UiLanguage } from '@/protocol'
import { marketStore } from '@/store'
import { TrustBadge } from './TrustBadge'

interface PendingUninstallTarget {
  packageId: string
  dllFilename: string
  displayName: string
}

function formatStagedAction(lang: UiLanguage, action: StagedOperationSummary['action']): string {
  switch (action) {
    case 'install': return t(lang, 'stepInstall')
    case 'update': return t(lang, 'stepUpdate')
    case 'uninstall': return t(lang, 'uninstallBtn')
  }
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
  const [confirmRestartOpen, setConfirmRestartOpen] = React.useState(false)

  return (
    <div className="space-y-4">
      {/* GakuLoader Self-Update Card */}
      <Card data-testid="loader-core-card">
        <CardHeader className="pb-2">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <CardTitle className="flex items-center gap-2 text-gaku-md">
                <RiShieldCheckFill className="size-4 text-primary" />
                {t(lang, 'loaderCoreCardTitle')}
              </CardTitle>
              <CardDescription>
                v{snapshot.host.loaderVersion} · ABI v{snapshot.host.pluginAbiVersion} · GakuUpdater:{' '}
                {snapshot.host.updaterPresent ? t(lang, 'updaterReady') : t(lang, 'updaterMissing')}
              </CardDescription>
            </div>
            <div className="flex items-center gap-2">
              {loaderHasUpdate && (
                <Badge variant="warning">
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

      {/* Auto-Stage Card */}
      <Card data-testid="magpie-autostage-card">
        <CardHeader className="pb-2">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="flex items-center gap-2 text-gaku-md">
              <RiSparkling2Fill className="size-4 text-primary" />
              {t(lang, 'autoStageTitle')}
            </CardTitle>
            <div className="flex items-center gap-3">
              <label className="flex cursor-pointer items-center gap-1.5 text-gaku-xs">
                <input
                  type="checkbox"
                  checked={snapshot.settings.autoStageOfficial}
                  onChange={(e) => void marketStore.updateSettings({ autoStageOfficial: e.target.checked })}
                  data-testid="toggle-autostage"
                />
                <span>{t(lang, 'autoLabel')}</span>
              </label>
              <Button
                type="button"
                variant="outline"
                size="sm"
                disabled={snapshot.busy.active}
                onClick={() => void marketStore.stageAllOfficial()}
                data-testid="stage-all-official-btn"
              >
                {t(lang, 'stageAllOfficialBtn')}
              </Button>
            </div>
          </div>
        </CardHeader>
        {snapshot.autoStageHistory.length > 0 && (
          <CardContent className="space-y-1 pt-1">
            {snapshot.autoStageHistory.slice(0, 5).map((h, i) => (
              <div key={`${h.txId}-${i}`} className="flex items-center justify-between rounded bg-muted/40 px-2.5 py-1 font-mono text-gaku-micro">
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

      {/* Pending Staging Queue */}
      <Card data-testid="staging-queue-card">
        <CardHeader className="pb-2">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="text-gaku-md">{t(lang, 'pendingQueueTitle')}</CardTitle>
            <div className="flex flex-wrap items-center gap-2">
              <label className="flex cursor-pointer items-center gap-1.5 text-gaku-xs">
                <input
                  type="checkbox"
                  checked={snapshot.host.updaterArmedOnExit}
                  onChange={(e) => void marketStore.armUpdaterOnExit(e.target.checked)}
                  data-testid="toggle-arm-on-exit"
                />
                <span>{t(lang, 'applyOnNextLaunch')}</span>
              </label>
              <Button
                type="button"
                size="sm"
                disabled={snapshot.stagedOperations.length === 0}
                onClick={() => setConfirmRestartOpen(true)}
                data-testid="restart-apply-now-btn"
              >
                <RiRestartFill className="size-3.5" />
                {t(lang, 'restartNowToApply')}
              </Button>
            </div>
          </div>
        </CardHeader>
        <CardContent className="space-y-2">
          {snapshot.stagedOperations.length === 0 ? (
            <div className="rounded border border-dashed px-3 py-3 text-center text-gaku-xs text-muted-foreground">
              {t(lang, 'noPendingStaged')}
            </div>
          ) : (
            snapshot.stagedOperations.map((op) => (
              <div key={op.txId} className="flex items-center justify-between rounded border px-3 py-2 text-gaku-xs">
                <div className="font-mono">
                  <span className="font-semibold">{op.packageId}</span> · {formatStagedAction(lang, op.action)}{' '}
                  {op.targetVersion ? `v${op.targetVersion}` : ''} · {tf(lang, 'fileCount', { count: op.fileCount })}
                  {op.requiresCoreUpdater && (
                    <Badge variant="warning" className="ml-2">
                      {t(lang, 'coreUpdaterBadge')}
                    </Badge>
                  )}
                </div>
                <Button type="button" variant="ghost" size="sm" onClick={() => void marketStore.cancelStaged(op.txId)}>
                  {t(lang, 'cancelStagedBtn')}
                </Button>
              </div>
            ))
          )}
        </CardContent>
      </Card>

      {/* Installed Plugins & Receipts */}
      <Alert variant="info">
        <AlertDescription className="text-gaku-xs">{t(lang, 'userDataNotice')}</AlertDescription>
      </Alert>

      <div className="divide-y rounded-md border bg-card text-card-foreground" data-testid="installed-plugins-list">
        {snapshot.localPlugins.length === 0 ? (
          <div className="px-3.5 py-4 text-center text-gaku-xs text-muted-foreground">
            {t(lang, 'noInstalledPlugins')}
          </div>
        ) : (
          snapshot.localPlugins.map((lp) => {
            const rec = lp.receipt ?? snapshot.receipts[lp.pluginId]
            const isSelf = lp.pluginId === 'gaku.market'
            const displayName = lp.name || lp.dllFilename
            const targetId = lp.pluginId || lp.dllFilename
            return (
              <div key={lp.dllFilename} className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5">
                <div className="min-w-0 flex-1 space-y-0.5">
                  <div className="flex flex-wrap items-center gap-1.5">
                    <span className="font-semibold">{displayName}</span>
                    {lp.isSystemPlugin && <Badge variant="outline">{t(lang, 'systemPluginBadge')}</Badge>}
                    {rec && <TrustBadge tier={rec.originTier} lang={lang} />}
                    <span className="font-mono text-gaku-xs text-muted-foreground">
                      v{lp.version || rec?.version || '?'} · {lp.dllFilename}
                    </span>
                  </div>
                  {rec && (
                    <div className="font-mono text-gaku-micro text-muted-foreground">
                      {t(lang, 'originLabel')}: {rec.repoFullName || rec.originFeedId} ·{' '}
                      {tf(lang, 'ownedFileCount', { count: rec.ownedFiles.length })}
                    </div>
                  )}
                </div>

                <div className="flex items-center gap-2">
                  <label className="flex cursor-pointer items-center gap-1.5 text-gaku-xs">
                    <input
                      type="checkbox"
                      checked={lp.configuredEnabled}
                      disabled={lp.isAuxiliary}
                      onChange={(e) => void marketStore.setPluginEnabled(lp.dllFilename, e.target.checked)}
                      data-testid={`enable-toggle-${lp.dllFilename}`}
                    />
                    <span>{lp.configuredEnabled ? t(lang, 'enabledLabel') : t(lang, 'disabledLabel')}</span>
                  </label>
                  {!isSelf && !lp.isAuxiliary && (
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

      <ConfirmDialog
        open={confirmRestartOpen}
        onOpenChange={setConfirmRestartOpen}
        title={tf(lang, 'confirmRestartTitle', { count: snapshot.stagedOperations.length })}
        description={tf(lang, 'confirmRestartDesc', { count: snapshot.stagedOperations.length })}
        confirmLabel={t(lang, 'restartConfirmBtn')}
        cancelLabel={t(lang, 'cancelStagedBtn')}
        onConfirm={() => void marketStore.applyNow()}
        dialogTestId="confirm-restart-dialog"
        confirmTestId="confirm-restart-btn"
        cancelTestId="cancel-restart-btn"
      />
    </div>
  )
}
