import * as React from 'react'
import {
  RiAlertFill,
  RiCheckFill,
  RiCloseLine,
  RiDownload2Fill,
  RiExternalLinkLine,
  RiGitBranchLine,
  RiLoader4Fill,
  RiStarLine,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Separator } from '@/components/ui/separator'
import { Skeleton } from '@/components/ui/skeleton'
import { pickLocalizedText, t, tf, tierLabel } from '@/i18n'
import {
  compareSemVer,
  extractRepoHost,
  findLocalMatchForCatalogEntry,
  formatCardVersion,
  formatVersionWithRevision,
  getCandidateSourceReleases,
  getReleasePreferences,
  isExternalDownloadEntry,
  resolveEntryCompatibility,
  resolvePackageAction,
  selectCandidateRelease,
} from '@/lib/catalogUtils'
import type { CatalogEntry, InstallPlan, MarketSnapshot, ReleaseChannel } from '@/protocol'
import { marketStore } from '@/store'
import { ExternalDownloadButton } from './ExternalDownloadButton'
import { MarkdownView } from './MarkdownView'
import { isDarkAppearanceTheme, PluginIcon } from './PluginIcon'
import { ChannelReviewBadges, TrustBadge } from './TrustBadge'

export function DetailModal({
  entry,
  snapshot,
  plan,
  loading = false,
  loadError = null,
}: {
  entry: CatalogEntry
  snapshot: MarketSnapshot
  plan: InstallPlan | null
  loading?: boolean
  loadError?: string | null
}) {
  const lang = snapshot.settings.language
  const localMatch = findLocalMatchForCatalogEntry(entry, snapshot)
  const { receipt } = localMatch
  const pref = getReleasePreferences(snapshot, entry.id, receipt)
  const [docTab, setDocTab] = React.useState<'readme' | 'releaseNotes' | 'changelog'>('readme')
  const [channel, setChannel] = React.useState<ReleaseChannel>(pref.channel)
  const [pinnedVersion, setPinnedVersion] = React.useState(pref.pinnedVersion)

  React.useEffect(() => {
    setDocTab('readme')
  }, [entry.id, entry.repoFullName])

  React.useEffect(() => {
    void marketStore.fetchDetailLang(lang)
  }, [lang])

  React.useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === 'Escape') {
        marketStore.closeDetail()
      }
    }
    window.addEventListener('keydown', onKeyDown)
    return () => window.removeEventListener('keydown', onKeyDown)
  }, [])

  const displayName = pickLocalizedText(entry.name, entry.localizedNames, lang)
  const displaySummary = pickLocalizedText(entry.summary, entry.localizedSummaries, lang)
  const selectedRelease = selectCandidateRelease(entry, channel, pinnedVersion, receipt)
  const externalDownload = isExternalDownloadEntry(entry)
  const action = externalDownload ? undefined : resolvePackageAction(localMatch, selectedRelease, Boolean(pinnedVersion))
  const staged = snapshot.stagedOperations.some((operation) => operation.packageId === entry.id)
  const displayVersion = formatCardVersion(
    entry, snapshot.catalog, selectedRelease?.version ?? (entry.hasRelease ? '' : entry.version ?? ''),
  )
  const showRevZero = Boolean(
    selectedRelease && localMatch.installedRevision != null && selectedRelease.revision != null &&
      compareSemVer(localMatch.installedVersion, selectedRelease.version) === 0 &&
      localMatch.installedRevision !== selectedRelease.revision,
  )
  const headerVersionText = formatVersionWithRevision(
    displayVersion, selectedRelease ? selectedRelease.revision : entry.revision, { showZero: showRevZero },
  )
  const localVersionText = formatVersionWithRevision(localMatch.installedVersion, localMatch.installedRevision, {
    showZero: showRevZero,
  })

  const exactReadme = entry.readmeByLang?.[lang]
  const readmeText =
    exactReadme ??
    entry.readmeByLang?.default ??
    entry.readmeByLang?.en ??
    entry.readmeByLang?.['zh-CN'] ??
    displaySummary
  const isFallbackReadme =
    !loading &&
    docTab === 'readme' &&
    !exactReadme &&
    Boolean(entry.readmeByLang?.default) &&
    Boolean(entry.attemptedReadmeLangs?.includes(lang))

  const sourceReleases = getCandidateSourceReleases(entry, receipt) ?? []
  const releases = [...sourceReleases, ...entry.releases]
  const versionOptions = new Set(releases
    .filter((r) => channel === 'prerelease' || !r.prerelease || r.version === pinnedVersion)
    .map((r) => r.version))
  const releaseVersionCounts = new Map<string, number>()
  for (const r of sourceReleases.length > 0 ? sourceReleases : entry.releases) {
    releaseVersionCounts.set(r.version, (releaseVersionCounts.get(r.version) ?? 0) + 1)
  }
  const uniqueChannelReleases = Array.from(versionOptions)
    .map((version) => selectCandidateRelease(entry, channel, version, receipt))
    .filter((release) => release !== undefined)
  const compatVerdict = resolveEntryCompatibility(entry, snapshot, lang)
  const headerVersionMeta = selectedRelease
    ? [
        selectedRelease.releaseTag && selectedRelease.releaseTag !== `v${displayVersion}`
          ? selectedRelease.releaseTag
          : '',
        selectedRelease.publishedAtUtc ? selectedRelease.publishedAtUtc.slice(0, 10) : '',
      ]
        .filter(Boolean)
        .join(' · ')
    : ''
  const primaryPlanStep = plan ? plan.steps.find((s) => s.packageId === entry.id) ?? plan.steps[0] : undefined
  const planRelease = primaryPlanStep
    ? releases.find(
        (r) =>
          r.version === primaryPlanStep.targetVersion &&
          (r.revision ?? null) === (primaryPlanStep.targetRevision ?? null),
      ) ?? releases.find((r) => r.version === primaryPlanStep.targetVersion)
    : selectedRelease
  const planReleaseNotesEl = planRelease?.releaseNotes?.trim() ? (
    <div className="space-y-1" data-testid="install-plan-release-notes">
      <div className="flex items-center justify-between text-gaku-micro text-muted-foreground">
        <span>{t(lang, 'releaseNotesTab')}</span>
        <span className="font-mono tabular-nums">
          {formatVersionWithRevision(planRelease.version, planRelease.revision)}
        </span>
      </div>
      <div className="max-h-36 overflow-y-auto rounded border border-border bg-background p-2.5">
        <MarkdownView content={planRelease.releaseNotes} />
      </div>
    </div>
  ) : null

  const formatReleaseLabel = (r: (typeof uniqueChannelReleases)[number]) => {
    const showZero =
      (releaseVersionCounts.get(r.version) ?? 0) > 1 ||
      Boolean(localMatch.installedVersion === r.version && localMatch.installedRevision != null)
    return `${formatVersionWithRevision(r.version, r.revision, { showZero })}${
      r.prerelease ? ` (${t(lang, 'prereleaseTag')})` : ''
    }`
  }

  return (
    <div
      className="fixed inset-0 z-50 flex items-center justify-center bg-black/60 p-4"
      role="dialog"
      aria-modal="true"
      data-testid="detail-modal"
      onClick={(e) => {
        if (e.target === e.currentTarget) {
          marketStore.closeDetail()
        }
      }}
    >
      <div className="relative flex max-h-[90vh] w-full max-w-3xl flex-col overflow-hidden rounded-md border bg-card text-card-foreground shadow-lg">
        {loading && (
          <div
            className="absolute inset-x-0 top-0 z-10 h-0.5 overflow-hidden bg-muted"
            role="progressbar"
            aria-label={t(lang, 'loadingDocs')}
            data-testid="detail-progress-bar"
          >
            <div className="animate-gaku-progress h-full w-1/3 bg-primary" />
          </div>
        )}
        {/* Header */}
        <div className="flex items-start justify-between gap-3 border-b px-5 py-3.5">
          <div className="flex min-w-0 items-start gap-3">
            <PluginIcon
              entry={entry}
              isDarkTheme={isDarkAppearanceTheme(snapshot.appearance.theme)}
              testId="detail-icon"
            />
            <div className="min-w-0">
              <div className="flex flex-wrap items-center gap-2">
                <h2 className="text-gaku-lg font-semibold">{displayName}</h2>
                {headerVersionText && headerVersionText !== localVersionText && (
                  <span className="font-mono text-gaku-xs text-muted-foreground" data-testid="detail-version">
                    {headerVersionText}
                  </span>
                )}
                {localVersionText && (
                  <span className="text-gaku-xs text-muted-foreground" data-testid="detail-installed-version">
                    {t(lang, 'installedBadge')} <span className="font-mono tabular-nums">{localVersionText}</span>
                  </span>
                )}
                {headerVersionMeta && (
                  <span className="font-mono text-gaku-micro text-muted-foreground" data-testid="detail-version-meta">
                    {headerVersionMeta}
                  </span>
                )}
                <ChannelReviewBadges
                  channel={entry.distributionChannel}
                  reviewStatus={entry.reviewStatus}
                  entry={entry}
                  snapshot={snapshot}
                  lang={lang}
                />
                {entry.kind === 'component' && (
                  <Badge variant="secondary" data-testid="detail-kind-badge">
                    {t(lang, 'componentBadge')}
                  </Badge>
                )}
              </div>
              <p className="mt-0.5 text-gaku-xs text-muted-foreground">
                <span className="font-mono">{entry.id}</span>
                {entry.authors.length > 0 ? ` · ${t(lang, 'authorsLabel')}: ${entry.authors.join(', ')}` : ''}
                {entry.maintainers && entry.maintainers.length > 0
                  ? ` · ${t(lang, 'maintainersLabel')}: ${entry.maintainers.join(', ')}`
                  : ''}
                {entry.license && (
                  <>
                    {' · '}
                    <span className="font-mono">{entry.license}</span>
                  </>
                )}
                {typeof entry.stars === 'number' && entry.stars > 0 && (
                  <>
                    {' · ★ '}
                    <span className="font-mono tabular-nums">{entry.stars}</span>
                  </>
                )}
              </p>
            </div>
          </div>
          <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.closeDetail()} data-testid="close-detail-btn">
            <RiCloseLine className="size-4" />
            {t(lang, 'closeBtn')}
          </Button>
        </div>

        {/* Body */}
        <div className="flex-1 space-y-4 overflow-y-auto px-5 py-4 text-gaku-sm">
          {/* Channel / Version / Install actions */}
          <div className="flex flex-wrap items-end gap-3 rounded-md border bg-muted/30 p-3">
            {!externalDownload && (
              <>
                <div className="space-y-1 text-gaku-xs">
                  <span className="block text-muted-foreground">{t(lang, 'channelLabel')}</span>
                  <Select
                    value={channel}
                    onValueChange={(v) => {
                      const next = v as ReleaseChannel
                      marketStore.clearPlan()
                      setChannel(next)
                      void marketStore.setPackagePreferences(entry.id, { channel: next, pinnedVersion })
                    }}
                    items={{
                      stable: t(lang, 'channelStable'),
                      prerelease: t(lang, 'channelPrerelease'),
                    }}
                  >
                    <SelectTrigger className="h-7 px-2 text-gaku-xs" data-testid="detail-channel-select">
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="stable" className="text-gaku-xs">{t(lang, 'channelStable')}</SelectItem>
                      <SelectItem value="prerelease" className="text-gaku-xs">{t(lang, 'channelPrerelease')}</SelectItem>
                    </SelectContent>
                  </Select>
                </div>

                <div className="space-y-1 text-gaku-xs">
                  <span className="block text-muted-foreground">{t(lang, 'versionPinLabel')}</span>
                  <Select
                    value={pinnedVersion}
                    onValueChange={(next) => {
                      marketStore.clearPlan()
                      setPinnedVersion(next)
                      void marketStore.setPackagePreferences(entry.id, { channel, pinnedVersion: next })
                    }}
                    items={{
                      '': t(lang, 'latestInChannel'),
                      ...Object.fromEntries(uniqueChannelReleases.map((r) => [r.version, formatReleaseLabel(r)])),
                    }}
                  >
                    <SelectTrigger className="h-7 px-2 text-gaku-xs" data-testid="detail-version-select">
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="" className="text-gaku-xs">{t(lang, 'latestInChannel')}</SelectItem>
                      {uniqueChannelReleases.map((r) => (
                        <SelectItem
                          key={`${r.version}-${r.revision ?? ''}-${r.releaseTag ?? ''}`}
                          value={r.version}
                          className="text-gaku-xs"
                        >
                          {formatReleaseLabel(r)}
                        </SelectItem>
                      ))}
                    </SelectContent>
                  </Select>
                </div>
              </>
            )}
            <div className="ml-auto flex items-center gap-2">
              {entry.repositoryUrl && (
                <Button
                  type="button"
                  variant="outline"
                  size="sm"
                  onClick={() => void marketStore.openExternalUrl(entry.repositoryUrl)}
                >
                  <RiExternalLinkLine className="size-3.5" />
                  {extractRepoHost(entry.repositoryUrl) === 'gitee.com' ? 'Gitee' : 'GitHub'}
                </Button>
              )}
              {staged ? (
                <Badge variant="default">{t(lang, 'restartPendingBadge')}</Badge>
              ) : externalDownload ? (
                <ExternalDownloadButton entry={entry} lang={lang} testId="detail-external-download-btn" />
              ) : action && (
                <Button
                  type="button"
                  size="sm"
                  variant={action === 'downgradeBtn' ? 'outline' : 'default'}
                  disabled={snapshot.busy.active}
                  onClick={() =>
                    void marketStore.planInstall(entry.id, {
                      repoFullName: entry.repoFullName,
                      version: pinnedVersion || undefined,
                      channel,
                    })
                  }
                  data-testid="detail-install-btn"
                >
                  <RiDownload2Fill className="size-3.5" />
                  {t(lang, action)}
                </Button>
              )}
            </div>
          </div>

          {!externalDownload && !entry.hasRelease && (
            <Alert variant="default" data-testid="detail-no-release-alert">
              <AlertDescription className="text-gaku-xs">{t(lang, 'noReleaseTooltip')}</AlertDescription>
            </Alert>
          )}
          {!externalDownload && entry.hasRelease && !selectedRelease && (
            <Alert variant="default">
              <AlertDescription className="text-gaku-xs">
                {t(lang, pinnedVersion ? 'pinnedReleaseUnavailable' : 'channelReleaseUnavailable')}
              </AlertDescription>
            </Alert>
          )}

          {/* Install Plan Preview & Origin Pinning Confirmation */}
          {plan && (
            <div className="space-y-2.5 rounded-md border border-primary/40 bg-primary/5 p-3" data-testid="install-plan-panel">
              <div className="font-semibold">{t(lang, 'confirmPlanTitle')}</div>
              {(plan.blockReason || plan.requiresOverwrite || plan.fileOwnershipConflicts.length > 0) && (
                <Alert
                  variant={
                    plan.originPin.requiresUserConfirmation || plan.requiresReplacement || plan.requiresOverwrite
                      ? 'warning'
                      : 'destructive'
                  }
                  className="py-2"
                  data-testid={
                    plan.requiresOverwrite || (plan.requiresReplacement && plan.conflictingRepo === 'local-manual')
                      ? 'confirm-overwrite-alert'
                      : plan.requiresReplacement
                        ? 'confirm-replace-alert'
                        : !plan.allowed && plan.fileOwnershipConflicts.length > 0
                          ? 'file-ownership-conflict-alert'
                          : 'install-plan-block-alert'
                  }
                >
                  <RiAlertFill className="mt-0.5 size-4 shrink-0" />
                  <AlertDescription className="space-y-2 text-gaku-xs">
                    {plan.requiresOverwrite ? (
                      <>
                        <div>
                          {tf(lang, 'confirmLocalOverwriteDesc', {
                            pkg: entry.id,
                            ver: plan.conflictingVersion ? `v${plan.conflictingVersion}` : '',
                          })}
                        </div>
                        {(plan.unmanagedFiles?.length || plan.fileOwnershipConflicts.length) > 0 && (
                          <ul className="list-disc space-y-0.5 pl-4 font-mono">
                            {(plan.unmanagedFiles ?? plan.fileOwnershipConflicts).map((f) => (
                              <li key={f}>{f}</li>
                            ))}
                          </ul>
                        )}
                        <div className="flex items-center gap-2">
                          <Button
                            type="button"
                            size="sm"
                            onClick={() =>
                              void marketStore.executeInstall(entry.id, {
                                repoFullName: entry.repoFullName,
                                version: pinnedVersion || undefined,
                                channel,
                                confirmReplace: true,
                                confirmOverwrite: true,
                              })
                            }
                            data-testid="confirm-overwrite-install-btn"
                          >
                            {t(lang, 'confirmOverwriteBtn')}
                          </Button>
                          <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.clearPlan()}>
                            {t(lang, 'cancelStagedBtn')}
                          </Button>
                        </div>
                      </>
                    ) : plan.requiresReplacement && plan.conflictingRepo === 'local-manual' ? (
                      <>
                        <div>
                          {tf(lang, 'confirmLocalOverwriteDesc', {
                            pkg: plan.conflictingPackageId || entry.id,
                            ver: plan.conflictingVersion ? `v${plan.conflictingVersion}` : '',
                          })}
                        </div>
                        <div className="flex items-center gap-2">
                          <Button
                            type="button"
                            size="sm"
                            onClick={() =>
                              void marketStore.executeInstall(entry.id, {
                                repoFullName: entry.repoFullName,
                                version: pinnedVersion || undefined,
                                channel,
                                confirmReplace: true,
                              })
                            }
                            data-testid="confirm-replace-install-btn"
                          >
                            {t(lang, 'confirmOverwriteBtn')}
                          </Button>
                          <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.clearPlan()}>
                            {t(lang, 'cancelStagedBtn')}
                          </Button>
                        </div>
                      </>
                    ) : plan.requiresReplacement ? (
                      <>
                        <div>
                          {tf(lang, 'confirmCrossForkReplaceDesc', {
                            pkg: plan.conflictingPackageId || entry.id,
                            oldRepo: plan.conflictingRepo || t(lang, 'tierLocalManual'),
                            oldVer: plan.conflictingVersion ? `v${plan.conflictingVersion}` : '',
                            newRepo: entry.repoFullName || entry.primaryFeedId,
                          })}
                        </div>
                        <div className="flex items-center gap-2">
                          <Button
                            type="button"
                            size="sm"
                            onClick={() =>
                              void marketStore.executeInstall(entry.id, {
                                repoFullName: entry.repoFullName,
                                version: pinnedVersion || undefined,
                                channel,
                                confirmReplace: true,
                              })
                            }
                            data-testid="confirm-replace-install-btn"
                          >
                            {t(lang, 'replaceInstalledBtn')}
                          </Button>
                          <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.clearPlan()}>
                            {t(lang, 'cancelStagedBtn')}
                          </Button>
                        </div>
                      </>
                    ) : !plan.allowed && plan.fileOwnershipConflicts.length > 0 ? (
                      <>
                        <div className="font-semibold">{t(lang, 'fileOwnershipConflictTitle')}</div>
                        <div>{t(lang, 'fileOwnershipConflictHint')}</div>
                        <ul className="list-disc space-y-0.5 pl-4 font-mono">
                          {plan.fileOwnershipConflicts.map((c) => (
                            <li key={c}>{c}</li>
                          ))}
                        </ul>
                      </>
                    ) : (
                      <>
                        {plan.blockReason && <div>{plan.blockReason}</div>}
                        {plan.originPin.requiresUserConfirmation && (
                          <div className="flex items-center gap-2">
                            <Button
                              type="button"
                              size="sm"
                              onClick={() =>
                                void marketStore.executeInstall(entry.id, {
                                  repoFullName: entry.repoFullName,
                                  version: pinnedVersion || undefined,
                                  channel,
                                  confirmOriginSwitch: true,
                                  feedId: plan.originPin.candidateFeedId,
                                })
                              }
                              data-testid="confirm-origin-switch-btn"
                            >
                              {t(lang, 'switchOriginBtn')}
                            </Button>
                            <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.clearPlan()}>
                              {t(lang, 'cancelStagedBtn')}
                            </Button>
                          </div>
                        )}
                      </>
                    )}
                  </AlertDescription>
                </Alert>
              )}
              {!plan.allowed &&
                (plan.originPin.requiresUserConfirmation || plan.requiresReplacement || plan.requiresOverwrite) &&
                planReleaseNotesEl}
              {plan.allowed && (
                <>
                  <ul className="space-y-1 text-gaku-xs">
                    {plan.steps.map((s) => (
                      <li key={s.packageId} className="flex items-center gap-2">
                        <RiCheckFill className="size-3.5 text-success" />
                        <span>
                          <span className="font-mono">
                            {s.packageId} →{' '}
                            {formatVersionWithRevision(s.targetVersion, s.targetRevision, {
                              showZero: Boolean(
                                s.targetRevision != null && receipt?.version === s.targetVersion,
                              ),
                            })}
                          </span>{' '}
                          (
                          {s.isDependency
                            ? t(lang, 'stepDependency')
                            : s.isDowngrade
                              ? t(lang, 'stepDowngrade')
                              : s.isReplacement
                                ? t(lang, 'stepReplace')
                                : s.isUpdate
                                  ? t(lang, 'stepUpdate')
                                  : t(lang, 'stepInstall')}
                          )
                        </span>
                      </li>
                    ))}
                  </ul>
                  {planReleaseNotesEl}
                  <div className="flex items-center gap-2">
                    <Button
                      type="button"
                      size="sm"
                      onClick={() =>
                        void marketStore.executeInstall(entry.id, {
                          repoFullName: entry.repoFullName,
                          version: pinnedVersion || undefined,
                          channel,
                          confirmOriginSwitch: plan.originPin.requiresUserConfirmation,
                          confirmReplace: plan.requiresReplacement,
                        })
                      }
                      data-testid="confirm-execute-install-btn"
                    >
                      {t(lang, 'confirmExecuteBtn')}
                    </Button>
                    <Button type="button" variant="ghost" size="sm" onClick={() => marketStore.clearPlan()}>
                      {t(lang, 'cancelStagedBtn')}
                    </Button>
                  </div>
                </>
              )}
            </div>
          )}

          {/* Provenance & Upstream & Origin Pinning */}
          <div className="space-y-2" data-testid="detail-provenance-section">
            <h4 className="flex items-center gap-1.5 font-semibold">
              <RiGitBranchLine className="size-4 text-primary" />
              {t(lang, 'upstreamTitle')}
            </h4>
            <div className="grid gap-1.5 rounded border bg-muted/30 px-3 py-2 text-gaku-xs sm:grid-cols-2">
              {(entry.owner?.login || entry.repoFullName) && (
                <div className="flex items-center gap-2">
                  {entry.owner?.avatarUrl && (
                    <img
                      src={entry.owner.avatarUrl}
                      alt={entry.owner.displayName || entry.owner.login}
                      className="size-5 rounded-full border object-cover"
                    />
                  )}
                  <span className="text-muted-foreground">{t(lang, 'maintainersLabel')}:</span>
                  {entry.owner?.profileUrl ? (
                    <button
                      type="button"
                      className="font-mono underline hover:text-foreground"
                      onClick={() => void marketStore.openExternalUrl(entry.owner!.profileUrl!)}
                    >
                      {entry.owner.displayName || entry.owner.login}
                    </button>
                  ) : (
                    <span className="font-mono">
                      {entry.maintainers[0] || entry.owner?.displayName || entry.owner?.login || entry.authors[0]}
                    </span>
                  )}
                </div>
              )}
              {entry.repositoryUrl && (
                <div className="truncate">
                  <span className="text-muted-foreground">{t(lang, 'repositoryLabel')}: </span>
                  <button
                    type="button"
                    className="font-mono underline hover:text-foreground"
                    onClick={() => void marketStore.openExternalUrl(entry.repositoryUrl)}
                  >
                    {entry.repoFullName || entry.repositoryUrl}
                  </button>
                </div>
              )}
              {typeof entry.stars === 'number' && (
                <div className="flex items-center gap-1">
                  <RiStarLine className="size-3.5 text-muted-foreground" />
                  <span className="text-muted-foreground">{t(lang, 'starsLabel')}:</span>
                  <span className="font-mono">{entry.stars}</span>
                </div>
              )}
              {(entry.effectiveUpdatedAtUtc || entry.addedAtUtc) && (
                <div className="text-muted-foreground">
                  {entry.effectiveUpdatedAtUtc && (
                    <>
                      {t(lang, 'updatedAtLabel')}:{' '}
                      <span className="font-mono tabular-nums">{entry.effectiveUpdatedAtUtc}</span>
                    </>
                  )}
                  {entry.effectiveUpdatedAtUtc && entry.addedAtUtc ? ' · ' : ''}
                  {entry.addedAtUtc && (
                    <>
                      {t(lang, 'addedAtLabel')}:{' '}
                      <span className="font-mono tabular-nums">{entry.addedAtUtc}</span>
                    </>
                  )}
                </div>
              )}
            </div>

            {entry.upstream && (
              <div className="space-y-1 rounded border px-3 py-2 text-gaku-xs" data-testid="detail-upstream-box">
                <div>
                  <span className="text-muted-foreground">{t(lang, 'relationshipLabel')}: </span>
                  <Badge variant="outline" className="uppercase">
                    {entry.upstream.relationship}
                  </Badge>
                </div>
                {entry.upstream.repositoryUrl && (
                  <div className="truncate">
                    <span className="text-muted-foreground">{t(lang, 'upstreamRepoLabel')}: </span>
                    <button
                      type="button"
                      className="font-mono underline hover:text-foreground"
                      onClick={() => void marketStore.openExternalUrl(entry.upstream!.repositoryUrl)}
                    >
                      {entry.upstream.repositoryUrl}
                    </button>
                  </div>
                )}
                {entry.upstream.authors && entry.upstream.authors.length > 0 && (
                  <div>
                    <span className="text-muted-foreground">{t(lang, 'authorsLabel')}: </span>
                    <span className="font-mono">{entry.upstream.authors.join(', ')}</span>
                  </div>
                )}
              </div>
            )}

            {receipt && (
              <div className="rounded border bg-muted/30 px-3 py-2 text-gaku-xs">
                <span className="text-muted-foreground">{t(lang, 'pinnedOriginLabel')}: </span>
                <span>
                  {tierLabel(lang, receipt.originTier)}
                  {(receipt.repoFullName || (receipt.originFeedId && receipt.originFeedId !== 'official')) && (
                    <span className="font-mono">
                      {' '}
                      ({receipt.repoFullName || receipt.originFeedId})
                    </span>
                  )}
                </span>
              </div>
            )}
            <div className="space-y-1">
              <div className="text-gaku-xs text-muted-foreground">{t(lang, 'allSourcesLabel')}:</div>
              <div className="flex flex-wrap gap-2">
                {entry.allSources.map((src) => (
                  <div
                    key={`${src.tier}-${src.feedId}`}
                    className="flex items-center gap-1.5 rounded border px-2 py-1 text-gaku-xs"
                  >
                    <TrustBadge tier={src.tier} lang={lang} />
                    {(src.repoFullName || (src.feedId !== 'official' && src.feedId)) && (
                      <span className="font-mono">{src.repoFullName || src.feedId}</span>
                    )}
                  </div>
                ))}
              </div>
            </div>
          </div>

          <Separator />

          {/* Dependencies & Conflicts */}
          <div className="space-y-1.5">
            <h4 className="font-semibold">{t(lang, 'dependenciesTitle')}</h4>
            <div className="text-gaku-xs text-muted-foreground">
              {t(lang, 'minLoaderVersionLabel')}: <span className="font-mono">{entry.minLoaderVersion || '*'}</span>
            </div>
            <div className="text-gaku-xs text-muted-foreground" data-testid="detail-compat-status">
              {t(lang, 'compatLabel')}:{' '}
              <span className={compatVerdict.status === 'conflict' ? 'font-medium text-destructive' : 'text-foreground'}>
                {compatVerdict.tooltip}
              </span>
            </div>
            {entry.dependencies.length > 0 && (
              <div className="flex flex-wrap gap-1.5">
                {entry.dependencies.map((d) => (
                  <Badge key={d.id} variant={d.kind === 'required' ? 'default' : 'secondary'}>
                    {d.id} {d.versionRange} ({d.kind === 'required' ? t(lang, 'depRequired') : t(lang, 'depOptional')})
                  </Badge>
                ))}
              </div>
            )}
            {entry.conflicts.length > 0 && (
              <div className="flex flex-wrap gap-1.5">
                {entry.conflicts.map((c) => (
                  <Badge key={c.id} variant="destructive">
                    {t(lang, 'conflictPrefix')}: {c.id} {c.versionRange}
                  </Badge>
                ))}
              </div>
            )}
          </div>

          <Separator />

          {/* Multi-lang README & Changelog */}
          <div className="space-y-2">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <div className="flex gap-1">
                <Button
                  type="button"
                  size="sm"
                  variant={docTab === 'readme' ? 'default' : 'outline'}
                  onClick={() => setDocTab('readme')}
                  data-testid="detail-tab-readme"
                >
                  {t(lang, 'readmeTab')}
                </Button>
                <Button
                  type="button"
                  size="sm"
                  variant={docTab === 'releaseNotes' ? 'default' : 'outline'}
                  onClick={() => setDocTab('releaseNotes')}
                  data-testid="detail-tab-release-notes"
                >
                  {t(lang, 'releaseNotesTab')}
                </Button>
                <Button
                  type="button"
                  size="sm"
                  variant={docTab === 'changelog' ? 'default' : 'outline'}
                  onClick={() => setDocTab('changelog')}
                  data-testid="detail-tab-changelog"
                >
                  {t(lang, 'changelogTab')}
                </Button>
              </div>
              {docTab === 'releaseNotes' && selectedRelease && (
                <div
                  className="flex flex-wrap items-center gap-1.5 font-mono text-gaku-micro text-muted-foreground"
                  data-testid="release-notes-meta"
                >
                  <span>
                    {formatVersionWithRevision(selectedRelease.version, selectedRelease.revision, {
                      showZero: Boolean(
                        (releaseVersionCounts.get(selectedRelease.version) ?? 0) > 1 ||
                          (receipt && receipt.version === selectedRelease.version && receipt.revision != null),
                      ),
                    })}
                  </span>
                  {selectedRelease.releaseTag && selectedRelease.releaseTag !== `v${selectedRelease.version}` && (
                    <span>· {selectedRelease.releaseTag}</span>
                  )}
                  {selectedRelease.prerelease && <Badge variant="secondary">{t(lang, 'prereleaseTag')}</Badge>}
                  {selectedRelease.publishedAtUtc && <span>· {selectedRelease.publishedAtUtc.slice(0, 10)}</span>}
                </div>
              )}
            </div>
            {loading ? (
              <div
                className="space-y-2.5 rounded border bg-background p-3"
                data-testid="detail-docs-loading"
              >
                <div className="flex items-center gap-2 text-gaku-xs text-muted-foreground">
                  <RiLoader4Fill className="size-3.5 animate-spin text-primary" />
                  <span>{t(lang, 'loadingDocs')}</span>
                </div>
                <Skeleton className="h-4 w-2/5" />
                <Skeleton className="h-3 w-full" />
                <Skeleton className="h-3 w-11/12" />
                <Skeleton className="h-3 w-4/5" />
              </div>
            ) : (
              <>
                {loadError && (
                  <Alert variant="destructive" className="py-2" data-testid="detail-load-error">
                    <RiAlertFill className="size-4" />
                    <AlertDescription className="text-gaku-xs">
                      {t(lang, 'detailLoadFailed')}: {loadError}
                    </AlertDescription>
                  </Alert>
                )}
                {isFallbackReadme && (
                  <div
                    className="rounded border bg-muted/40 px-2.5 py-1.5 text-gaku-xs text-muted-foreground"
                    data-testid="readme-fallback-notice"
                  >
                    {tf(lang, 'readmeFallbackNotice', { lang })}
                  </div>
                )}
                <div
                  className="max-h-60 overflow-y-auto rounded border border-border bg-background p-3"
                  data-testid="detail-docs-content"
                >
                  {docTab === 'readme' ? (
                    <MarkdownView content={readmeText} />
                  ) : docTab === 'releaseNotes' ? (
                    selectedRelease?.releaseNotes?.trim() ? (
                      <MarkdownView content={selectedRelease.releaseNotes} />
                    ) : (
                      <p className="text-gaku-xs text-muted-foreground" data-testid="detail-no-release-notes">
                        {t(lang, 'noReleaseNotes')}
                      </p>
                    )
                  ) : entry.changelog?.trim() ? (
                    <MarkdownView content={entry.changelog} />
                  ) : (
                    <p className="text-gaku-xs text-muted-foreground">{t(lang, 'noChangelog')}</p>
                  )}
                </div>
              </>
            )}
          </div>
        </div>
      </div>
    </div>
  )
}
