import * as React from 'react'
import { RiDeleteBinLine, RiDownload2Fill, RiLoader4Fill, RiRefreshFill } from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { ConfirmDialog } from '@/components/ui/confirm-dialog'
import { Switch } from '@/components/ui/switch'
import { pickLocalizedText, t, tf } from '@/i18n'
import {
  compareSemVer,
  findLocalMatchForCatalogEntry,
  findCatalogMatchForLocal,
  findCatalogMatchForReceipt,
  formatVersionWithRevision,
  getReleasePreferences,
  resolveLocalOriginState,
  resolvePackageAction,
  selectCandidateRelease,
} from '@/lib/catalogUtils'
import type { CatalogEntry, InstallReceipt, LocalPluginInfo, MarketSnapshot, ReleaseChannel, UiLanguage } from '@/protocol'
import { marketStore } from '@/store'
import { MarkdownView } from './MarkdownView'
import { ChannelReviewBadges } from './TrustBadge'

interface PendingUninstallTarget {
  packageId: string
  dllFilename: string
  displayName: string
}

interface PendingUpdateTarget {
  packageId: string
  displayName: string
  currentVersionText: string
  targetVersionText: string
  releaseTag?: string
  publishedAtUtc?: string
  releaseNotes: string
  installOpts?: {
    repoFullName?: string
    channel?: ReleaseChannel
    version?: string
  }
}

function formatAutoStageStatus(lang: UiLanguage, status: string): string {
  if (status === 'applied') return t(lang, 'statusApplied')
  if (status === 'staged') return t(lang, 'stagedBadge')
  if (status === 'failed') return t(lang, 'statusFailed')
  return status
}

interface InstalledPackageItem {
  key: string
  targetId: string
  displayName: string
  dllFilename: string
  installedVer: string
  installedRev?: number | null
  subVersion: string
  isComponent: boolean
  canUninstall: boolean
  rec?: InstallReceipt
  lp?: LocalPluginInfo
  matchedEntry?: CatalogEntry
}

function buildInstalledSections(snapshot: MarketSnapshot, lang: UiLanguage): {
  runtimePlugins: InstalledPackageItem[]
  companionComponents: InstalledPackageItem[]
} {
  const runtimePlugins: InstalledPackageItem[] = []
  const companionComponents: InstalledPackageItem[] = []
  const coveredReceiptIds = new Set<string>()
  const coveredDlls = new Set<string>()

  for (const lp of snapshot.localPlugins) {
    const localCandidate = findCatalogMatchForLocal(lp, snapshot.catalog)
    const rec = lp.receipt ?? snapshot.receipts[lp.pluginId || localCandidate?.id || '']
    if (rec?.packageId) coveredReceiptIds.add(rec.packageId)
    if (lp.pluginId) coveredReceiptIds.add(lp.pluginId)
    if (lp.dllFilename) coveredDlls.add(lp.dllFilename.toLowerCase())

    const matchedEntry = rec ? findCatalogMatchForLocal(lp, snapshot.catalog, rec) : localCandidate
    const isComponent = rec?.kind === 'component' || matchedEntry?.kind === 'component'
    const targetId = lp.pluginId || lp.dllFilename
    const installedVer = lp.version || lp.peFileVersion || rec?.version || ''
    const installedRev = lp.revision ?? (installedVer === rec?.version ? rec.revision : undefined)
    const item: InstalledPackageItem = {
      key: lp.dllFilename || targetId,
      targetId,
      displayName: lp.name || (matchedEntry ? pickLocalizedText(matchedEntry.name, matchedEntry.localizedNames, lang) : lp.dllFilename),
      dllFilename: lp.dllFilename,
      installedVer,
      installedRev,
      subVersion: lp.subVersion,
      isComponent,
      canUninstall: lp.pluginId !== 'gakuloader.core' && !lp.isAuxiliary,
      rec,
      lp,
      matchedEntry,
    }
    if (isComponent) {
      companionComponents.push(item)
    } else {
      runtimePlugins.push(item)
    }
  }

  for (const rec of Object.values(snapshot.receipts)) {
    if (!rec.packageId || rec.packageId === 'gakuloader.core') continue
    if (coveredReceiptIds.has(rec.packageId)) continue
    if (rec.entryDll && coveredDlls.has(rec.entryDll.toLowerCase())) continue

    const matchedEntry = findCatalogMatchForReceipt(rec, snapshot.catalog)
    const isComponent = rec.kind === 'component' || matchedEntry?.kind === 'component'
    const displayName = matchedEntry
      ? pickLocalizedText(matchedEntry.name, matchedEntry.localizedNames, lang)
      : rec.packageId
    companionComponents.push({
      key: `receipt:${rec.packageId}`,
      targetId: rec.packageId,
      displayName,
      dllFilename: rec.entryDll || '',
      installedVer: rec.version,
      installedRev: rec.revision,
      subVersion: '',
      isComponent,
      canUninstall: true,
      rec,
      matchedEntry,
    })
  }

  return { runtimePlugins, companionComponents }
}

export function InstalledView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const loaderId = 'gakuloader.core'
  const loaderReceipt = snapshot.receipts[loaderId]
  const loaderEntry = (loaderReceipt && findCatalogMatchForReceipt(loaderReceipt, snapshot.catalog)) ??
    snapshot.catalog.find((c) => c.id === loaderId)
  const loaderMatch = loaderEntry ? findLocalMatchForCatalogEntry(loaderEntry, snapshot) : undefined
  const loaderPref = getReleasePreferences(snapshot, loaderId)
  const loaderCandidate = loaderEntry
    ? selectCandidateRelease(loaderEntry, loaderPref.channel, loaderPref.pinnedVersion, loaderReceipt)
    : undefined
  const loaderCurRev = loaderMatch?.installedRevision
  const loaderVersion = loaderMatch?.installedVersion ?? snapshot.host.loaderVersion
  const loaderStaged = snapshot.stagedOperations.some((op) => op.packageId === loaderId)
  const loaderHasUpdate = loaderMatch && !loaderStaged && resolvePackageAction(loaderMatch, loaderCandidate) === 'updateBtn'
  const loaderSameSemVerBump = Boolean(
    loaderHasUpdate && loaderCandidate && compareSemVer(loaderVersion, loaderCandidate.version) === 0,
  )

  const { runtimePlugins, companionComponents } = buildInstalledSections(snapshot, lang)

  const [pendingUninstall, setPendingUninstall] = React.useState<PendingUninstallTarget | null>(null)
  const [pendingUpdate, setPendingUpdate] = React.useState<PendingUpdateTarget | null>(null)

  const renderInstalledRow = (item: InstalledPackageItem, rowTestId?: string) => {
    const { targetId, displayName, dllFilename, installedVer, installedRev, subVersion, isComponent, canUninstall, rec, lp, matchedEntry } = item
    const { channel, pinnedVersion } = getReleasePreferences(snapshot, matchedEntry?.id ?? targetId, rec)
    const candidateRel = matchedEntry ? selectCandidateRelease(matchedEntry, channel, pinnedVersion, rec) : undefined
    const originState = resolveLocalOriginState(lp, matchedEntry, rec)
    const sameOrigin = originState === 'managed-same-origin'
    const isUnmanaged =
      originState === 'unmanaged-origin-known' ||
      originState === 'unmanaged-origin-unknown' ||
      originState === 'unmanaged-cross-origin'
    const isCrossOrigin = originState === 'managed-cross-origin' || originState === 'unmanaged-cross-origin'
    const action = resolvePackageAction({
      isSameRepoInstalled: sameOrigin,
      isUnmanagedLocalMatch: isUnmanaged,
      hasConflictingInstall: isCrossOrigin,
      installedVersion: installedVer,
      installedRevision: installedRev,
    }, candidateRel)
    const hasUpdate = action === 'updateBtn'
    const candidateIsNewerForTakeover = action === 'takeoverUpdateBtn'
    const canOfferTakeoverOrSwitch = action === 'takeoverBtn' || action === 'takeoverUpdateBtn' || action === 'replaceBtn'
    const isSameSemVerBump = Boolean(
      (hasUpdate || candidateIsNewerForTakeover) &&
        candidateRel &&
        installedVer &&
        compareSemVer(installedVer, candidateRel.version) === 0,
    )
    const staged = snapshot.stagedOperations.some((s) => s.packageId === targetId || (matchedEntry && s.packageId === matchedEntry.id))
    const versionText = installedVer
      ? formatVersionWithRevision(installedVer, installedRev, { showZero: isSameSemVerBump })
      : t(lang, 'versionUnknownLabel')
    const versionSubNote =
      lp?.versionSource === 'pe-resource' && installedVer ? t(lang, 'peVersionTag') : ''
    const updateBadgeLabel =
      isSameSemVerBump && candidateRel
        ? `${t(lang, 'updateAvailableBadge')}: ${formatVersionWithRevision(candidateRel.version, candidateRel.revision, { showZero: true })}`
        : candidateRel && !hasUpdate && candidateIsNewerForTakeover
          ? `${t(lang, 'updateAvailableBadge')}: ${formatVersionWithRevision(candidateRel.version, candidateRel.revision)}`
          : t(lang, 'updateAvailableBadge')

    return (
      <div
        key={item.key}
        className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5"
        data-testid={rowTestId}
      >
        <div className="min-w-0 flex-1 space-y-0.5">
          <div className="flex flex-wrap items-center gap-1.5">
            <span className="font-semibold">{displayName}</span>
            {isComponent && (
              <Badge variant="secondary" data-testid={`installed-component-badge-${targetId}`}>
                {t(lang, 'componentBadge')}
              </Badge>
            )}
            {originState === 'unmanaged-origin-known' && (
              <Badge variant="outline" data-testid={`installed-unmanaged-badge-${targetId}`}>
                {t(lang, 'unmanagedOriginKnownBadge')}
              </Badge>
            )}
            {originState === 'unmanaged-origin-unknown' && (
              <Badge variant="outline" data-testid={`installed-unmanaged-badge-${targetId}`}>
                {t(lang, 'unmanagedOriginUnknownBadge')}
              </Badge>
            )}
            {isCrossOrigin && (
              <Badge variant="warning" data-testid={`installed-cross-origin-badge-${targetId}`}>
                {t(lang, 'crossOriginBadge')}
              </Badge>
            )}
            {matchedEntry && originState !== 'unmanaged-origin-unknown' && !isCrossOrigin ? (
              <ChannelReviewBadges
                channel={matchedEntry.distributionChannel}
                reviewStatus={matchedEntry.reviewStatus}
                entry={matchedEntry}
                snapshot={snapshot}
                lang={lang}
                testIdSuffix={`installed-${targetId}`}
              />
            ) : rec ? (
              <ChannelReviewBadges
                channel={rec.originTier === 'official' ? 'community' : 'author'}
                reviewStatus={
                  rec.originTier === 'official' || rec.originTier === 'curated' ? 'reviewed' : 'unreviewed'
                }
                lang={lang}
                testIdSuffix={`installed-${targetId}`}
              />
            ) : null}
          </div>
          <div className="flex flex-wrap items-center gap-1.5 text-gaku-xs text-muted-foreground">
            <span className="font-mono tabular-nums">
              {versionText}
              {versionSubNote ? ` (${versionSubNote})` : ''}
              {subVersion ? ` (${subVersion})` : ''}
              {dllFilename ? ` · ${dllFilename}` : ''}
            </span>
            {staged ? (
              <Badge variant="default" data-testid={`installed-staged-badge-${targetId}`}>
                {t(lang, 'restartPendingBadge')}
              </Badge>
            ) : hasUpdate || candidateIsNewerForTakeover ? (
              <Badge variant="outline" data-testid={`installed-update-badge-${targetId}`}>
                {updateBadgeLabel}
              </Badge>
            ) : null}
          </div>
          {rec ? (
            <div className="text-gaku-micro text-muted-foreground">
              {t(lang, 'originLabel')}:{' '}
              <span className="font-mono">{rec.repoFullName || rec.originFeedId}</span> ·{' '}
              {tf(lang, 'ownedFileCount', { count: rec.ownedFiles.length })}
            </div>
          ) : (
            <div className="text-gaku-micro text-muted-foreground">
              {t(lang, 'originLabel')}:{' '}
              <span className="font-mono">
                {lp?.runtimeRepositoryUrl || t(lang, 'originUnknownLabel')}
              </span>
            </div>
          )}
        </div>

        <div className="flex items-center gap-2">
          {!staged && hasUpdate && matchedEntry && (
            <Button
              type="button"
              size="sm"
              disabled={snapshot.busy.active}
              onClick={() => {
                if (!candidateRel) return
                setPendingUpdate({
                  packageId: matchedEntry.id,
                  displayName,
                  currentVersionText: versionText,
                  targetVersionText: formatVersionWithRevision(candidateRel.version, candidateRel.revision, {
                    showZero: isSameSemVerBump,
                  }),
                  releaseTag: candidateRel.releaseTag,
                  publishedAtUtc: candidateRel.publishedAtUtc,
                  releaseNotes: candidateRel.releaseNotes,
                  installOpts: {
                    repoFullName: matchedEntry.repoFullName,
                    channel,
                  },
                })
              }}
              data-testid={`installed-update-btn-${targetId}`}
            >
              <RiDownload2Fill className="size-3.5" />
              {t(lang, 'updateBtn')}
            </Button>
          )}
          {!staged && canOfferTakeoverOrSwitch && matchedEntry && (
            <Button
              type="button"
              variant={isCrossOrigin ? 'outline' : 'secondary'}
              size="sm"
              disabled={snapshot.busy.active}
              onClick={() => {
                void marketStore.openDetail(matchedEntry.id, matchedEntry.repoFullName)
                void marketStore.planInstall(matchedEntry.id, {
                  repoFullName: matchedEntry.repoFullName,
                  channel,
                })
              }}
              data-testid={`installed-takeover-btn-${targetId}`}
            >
              <RiDownload2Fill className="size-3.5" />
              {t(lang, action)}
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
                  dllFilename,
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
  }

  return (
    <div className="space-y-4">
      {/* Loader Version Card */}
      <Card data-testid="loader-core-card">
        <CardHeader className="py-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="text-gaku-md">
              {t(lang, 'loaderCoreCardTitle')}
              <span className="font-mono tabular-nums">
                {formatVersionWithRevision(loaderVersion, loaderCurRev, {
                  showZero: loaderSameSemVerBump,
                })}
              </span>
            </CardTitle>
            <div className="flex items-center gap-2">
              {loaderStaged ? (
                <Badge variant="default">{t(lang, 'restartPendingBadge')}</Badge>
              ) : loaderHasUpdate && loaderCandidate && (
                <Badge variant="outline" data-testid="loader-update-badge">
                  {t(lang, 'updateAvailableBadge')}:{' '}
                  {formatVersionWithRevision(loaderCandidate.version, loaderCandidate.revision, {
                    showZero: loaderSameSemVerBump,
                  })}
                </Badge>
              )}
              {loaderHasUpdate && loaderEntry && loaderCandidate && (
                <Button
                  type="button"
                  size="sm"
                  disabled={snapshot.busy.active}
                  onClick={() => setPendingUpdate({
                    packageId: loaderId,
                    displayName: pickLocalizedText(loaderEntry.name, loaderEntry.localizedNames, lang),
                    currentVersionText: formatVersionWithRevision(loaderVersion, loaderCurRev, {
                      showZero: loaderSameSemVerBump,
                    }),
                    targetVersionText: formatVersionWithRevision(loaderCandidate.version, loaderCandidate.revision, {
                      showZero: loaderSameSemVerBump,
                    }),
                    releaseTag: loaderCandidate.releaseTag,
                    publishedAtUtc: loaderCandidate.publishedAtUtc,
                    releaseNotes: loaderCandidate.releaseNotes,
                    installOpts: { repoFullName: loaderEntry.repoFullName, channel: loaderPref.channel },
                  })}
                  data-testid="stage-loader-update-btn"
                >
                  <RiDownload2Fill className="size-3.5" />
                  {t(lang, 'updateBtn')}
                </Button>
              )}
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
            {snapshot.autoStageHistory.slice(0, 5).map((h, i) => {
              const sameVer = h.fromVersion === h.toVersion
              const showZeroRev = sameVer && (h.fromRevision != null || h.toRevision != null)
              return (
                <div
                  key={`${h.txId}-${i}`}
                  className="flex items-center justify-between rounded bg-muted/40 px-2.5 py-1 font-mono text-gaku-micro"
                >
                  <span>
                    {h.packageId}: {formatVersionWithRevision(h.fromVersion, h.fromRevision, { showZero: showZeroRev })} →{' '}
                    {formatVersionWithRevision(h.toVersion, h.toRevision, { showZero: showZeroRev })}
                  </span>
                  <Badge variant={h.status === 'failed' ? 'destructive' : 'success'}>
                    {formatAutoStageStatus(lang, h.status)}
                  </Badge>
                </div>
              )
            })}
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
          {runtimePlugins.length === 0 ? (
            <div className="px-3.5 py-4 text-center text-gaku-xs text-muted-foreground">
              {t(lang, 'noInstalledPlugins')}
            </div>
          ) : (
            runtimePlugins.map((item) => renderInstalledRow(item))
          )}
        </div>
      </div>

      {companionComponents.length > 0 && (
        <div className="space-y-2" data-testid="installed-components-section">
          <h3 className="text-gaku-md font-semibold">{t(lang, 'installedComponentsTitle')}</h3>
          <div className="divide-y rounded-md border bg-card text-card-foreground" data-testid="installed-components-list">
            {companionComponents.map((item) => renderInstalledRow(item, `installed-component-${item.targetId}`))}
          </div>
        </div>
      )}

      <ConfirmDialog
        open={pendingUpdate !== null}
        onOpenChange={(open) => {
          if (!open) setPendingUpdate(null)
        }}
        title={pendingUpdate ? tf(lang, 'confirmUpdateTitle', { target: pendingUpdate.displayName }) : ''}
        description={
          pendingUpdate
            ? tf(lang, 'confirmUpdateDesc', {
                from: pendingUpdate.currentVersionText,
                to: pendingUpdate.targetVersionText,
              })
            : ''
        }
        confirmLabel={t(lang, 'confirmExecuteBtn')}
        cancelLabel={t(lang, 'cancelStagedBtn')}
        confirmVariant="default"
        contentClassName="max-w-lg"
        onConfirm={() => {
          if (pendingUpdate) {
            void marketStore.executeInstall(pendingUpdate.packageId, pendingUpdate.installOpts)
          }
        }}
        dialogTestId="confirm-update-dialog"
        confirmTestId="confirm-update-btn"
        cancelTestId="cancel-update-btn"
      >
        {pendingUpdate && (
          <div className="space-y-2">
            <div className="flex flex-wrap items-center justify-between gap-2 text-gaku-micro text-muted-foreground">
              <span className="font-mono tabular-nums text-foreground" data-testid="confirm-update-versions">
                {pendingUpdate.currentVersionText} → {pendingUpdate.targetVersionText}
              </span>
              {(pendingUpdate.releaseTag || pendingUpdate.publishedAtUtc) && (
                <span className="font-mono">
                  {[
                    pendingUpdate.releaseTag ?? '',
                    pendingUpdate.publishedAtUtc ? pendingUpdate.publishedAtUtc.slice(0, 10) : '',
                  ]
                    .filter(Boolean)
                    .join(' · ')}
                </span>
              )}
            </div>
            <div
              className="max-h-48 overflow-y-auto rounded border border-border bg-background p-2.5"
              data-testid="confirm-update-release-notes"
            >
              {pendingUpdate.releaseNotes.trim() ? (
                <MarkdownView content={pendingUpdate.releaseNotes} />
              ) : (
                <p className="text-gaku-xs text-muted-foreground">{t(lang, 'noReleaseNotes')}</p>
              )}
            </div>
          </div>
        )}
      </ConfirmDialog>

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
