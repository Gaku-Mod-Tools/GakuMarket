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
import { t } from '@/i18n'
import type { MarketSnapshot } from '@/protocol'
import { marketStore } from '@/store'
import { TrustBadge } from './TrustBadge'

export function InstalledView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const loaderEntry = snapshot.catalog.find((c) => c.id === 'gakuloader.core')
  const latestLoaderVer = loaderEntry?.releases[0]?.version
  const loaderHasUpdate = Boolean(latestLoaderVer && latestLoaderVer !== snapshot.host.loaderVersion)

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
                {snapshot.host.updaterPresent ? 'Ready' : 'Missing'}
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

      {/* Magpie Auto-Stage Card */}
      <Card data-testid="magpie-autostage-card">
        <CardHeader className="pb-2">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <CardTitle className="flex items-center gap-2 text-gaku-md">
                <RiSparkling2Fill className="size-4 text-primary" />
                {t(lang, 'autoStageTitle')}
              </CardTitle>
              <CardDescription>{t(lang, 'autoStageDesc')}</CardDescription>
            </div>
            <div className="flex items-center gap-3">
              <label className="flex cursor-pointer items-center gap-1.5 text-gaku-xs">
                <input
                  type="checkbox"
                  checked={snapshot.settings.autoStageOfficial}
                  onChange={(e) => void marketStore.updateSettings({ autoStageOfficial: e.target.checked })}
                  data-testid="toggle-autostage"
                />
                <span>Auto</span>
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
                <Badge variant={h.status === 'failed' ? 'destructive' : 'success'}>{h.status}</Badge>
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
                onClick={() => void marketStore.applyNow()}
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
              No pending staged transactions.
            </div>
          ) : (
            snapshot.stagedOperations.map((op) => (
              <div key={op.txId} className="flex items-center justify-between rounded border px-3 py-2 text-gaku-xs">
                <div className="font-mono">
                  <span className="font-semibold">{op.packageId}</span> · {op.action}{' '}
                  {op.targetVersion ? `v${op.targetVersion}` : ''} · {op.fileCount} file(s)
                  {op.requiresCoreUpdater && <Badge variant="warning" className="ml-2">Core Updater</Badge>}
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

      <div className="space-y-2" data-testid="installed-plugins-list">
        {snapshot.localPlugins.map((lp) => {
          const rec = lp.receipt ?? snapshot.receipts[lp.pluginId]
          const isSelf = lp.pluginId === 'gaku.market'
          return (
            <Card key={lp.dllFilename}>
              <CardContent className="flex flex-wrap items-center justify-between gap-3 py-3">
                <div className="min-w-0 flex-1 space-y-0.5">
                  <div className="flex flex-wrap items-center gap-1.5">
                    <span className="font-semibold">{lp.name || lp.dllFilename}</span>
                    {lp.isSystemPlugin && <Badge variant="outline">{t(lang, 'systemPluginBadge')}</Badge>}
                    {rec && <TrustBadge tier={rec.originTier} lang={lang} />}
                    <span className="font-mono text-gaku-xs text-muted-foreground">
                      v{lp.version || rec?.version || '?'} · {lp.dllFilename}
                    </span>
                  </div>
                  {rec && (
                    <div className="font-mono text-gaku-micro text-muted-foreground">
                      Origin: {rec.originFeedId} · {rec.ownedFiles.length} owned file(s)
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
                    <span>{lp.configuredEnabled ? 'Enabled' : 'Disabled'}</span>
                  </label>
                  {!isSelf && !lp.isAuxiliary && (
                    <Button
                      type="button"
                      variant="outline"
                      size="sm"
                      onClick={() => void marketStore.uninstall(lp.pluginId || lp.dllFilename, lp.dllFilename)}
                      data-testid={`uninstall-btn-${lp.pluginId || lp.dllFilename}`}
                    >
                      <RiDeleteBinLine className="size-3.5" />
                      {t(lang, 'uninstallBtn')}
                    </Button>
                  )}
                </div>
              </CardContent>
            </Card>
          )
        })}
      </div>
    </div>
  )
}
