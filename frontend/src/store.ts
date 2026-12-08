import { useSyncExternalStore } from 'react'
import { getMarketBridge } from './bridge'
import { resolveFallbackLanguage, t, tf } from './i18n'
import type {
  CatalogEntry,
  InstallPlan,
  MarketAppearance,
  MarketBridgeClient,
  MarketSnapshot,
  ReleaseChannel,
  TrustTier,
  UiLanguage,
} from './protocol'

export interface ActionNotice {
  kind: 'info' | 'success' | 'error'
  text: string
}

export interface MarketStoreState {
  ready: boolean
  connected: boolean
  bridgeKind: 'webview2' | 'mock' | null
  error: string | null
  notice: ActionNotice | null
  supportedMethods: string[]
  snapshot: MarketSnapshot | null
  selectedDetail: CatalogEntry | null
  detailLoading: boolean
  detailRequestId: string | null
  detailError: string | null
  activePlan: InstallPlan | null
  appearance: MarketAppearance
}

const INITIAL: MarketStoreState = {
  ready: false,
  connected: false,
  bridgeKind: null,
  error: null,
  notice: null,
  supportedMethods: [],
  snapshot: null,
  selectedDetail: null,
  detailLoading: false,
  detailRequestId: null,
  detailError: null,
  activePlan: null,
  appearance: { theme: 0, uiScale: 1 },
}

function errorDetail(err: unknown): string {
  return err instanceof Error ? err.message : String(err)
}

function formatUninstallError(lang: UiLanguage, packageId: string, err: unknown): string {
  const rawMsg = errorDetail(err)
  const errObj = err as { code?: string; details?: { dependents?: unknown; blockedBy?: unknown } } | null
  const code = (errObj?.code ?? '').toLowerCase()
  const rawDeps = Array.isArray(errObj?.details?.dependents)
    ? errObj!.details!.dependents
    : Array.isArray(errObj?.details?.blockedBy)
      ? errObj!.details!.blockedBy
      : []
  const deps = rawDeps.filter((x): x is string => typeof x === 'string' && x.trim().length > 0)
  const isReverseDep =
    deps.length > 0 ||
    code.includes('depend') ||
    code.includes('reverse') ||
    code.includes('blocked') ||
    /required by|depend|反向依赖|依賴|依存/i.test(rawMsg)

  if (isReverseDep) {
    const missingDeps = deps.filter((d) => !rawMsg.toLowerCase().includes(d.toLowerCase()))
    const detail = missingDeps.length > 0 ? `${rawMsg} (${missingDeps.join(', ')})` : rawMsg
    return tf(lang, 'errUninstallBlockedByDependents', { id: packageId, detail })
  }
  return tf(lang, 'errUninstall', { id: packageId, detail: rawMsg })
}

function isSameCatalogEntry(a: CatalogEntry, b: CatalogEntry): boolean {
  if (a.entryKey && b.entryKey) {
    return a.entryKey.toLowerCase() === b.entryKey.toLowerCase()
  }
  return (
    a.id === b.id &&
    (a.repoFullName ?? '').toLowerCase() === (b.repoFullName ?? '').toLowerCase()
  )
}

class MarketStore {
  private state: MarketStoreState = INITIAL
  private readonly listeners = new Set<() => void>()
  private unsubs: Array<() => void> = []
  private detailAbort: AbortController | null = null
  private detailSeq = 0
  private planSeq = 0

  getSnapshot = (): MarketStoreState => this.state

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener)
    return () => this.listeners.delete(listener)
  }

  private getLang(): UiLanguage {
    return this.state.snapshot?.settings.language ?? resolveFallbackLanguage()
  }

  private setState(patch: Partial<MarketStoreState>): void {
    this.state = { ...this.state, ...patch }
    for (const l of this.listeners) l()
  }

  clearNotice(): void {
    this.setState({ notice: null })
  }

  clearPlan(): void {
    ++this.planSeq
    this.setState({ activePlan: null })
  }

  closeDetail(): void {
    this.cancelInFlightDetail()
    ++this.planSeq
    this.setState({
      selectedDetail: null,
      activePlan: null,
      detailLoading: false,
      detailRequestId: null,
      detailError: null,
    })
  }

  private cancelInFlightDetail(): void {
    if (this.detailAbort) {
      this.detailAbort.abort()
      this.detailAbort = null
    }
    const reqId = this.state.detailRequestId
    if (reqId) {
      const bridge = getMarketBridge()
      void bridge?.request('catalog.cancelDetail', { requestId: reqId }).catch(() => {})
    }
  }

  private mergeDetailEntry(entry: CatalogEntry): Partial<MarketStoreState> {
    const patch: Partial<MarketStoreState> = { selectedDetail: entry }
    if (this.state.snapshot) {
      const nextCatalog = this.state.snapshot.catalog.map((item) =>
        isSameCatalogEntry(item, entry) ? { ...item, ...entry } : item,
      )
      patch.snapshot = { ...this.state.snapshot, catalog: nextCatalog }
    }
    return patch
  }

  async start(): Promise<void> {
    this.cleanup()
    this.setState({
      notice: null,
      selectedDetail: null,
      detailLoading: false,
      detailRequestId: null,
      detailError: null,
      activePlan: null,
    })
    const bridge: MarketBridgeClient | null = getMarketBridge()
    if (!bridge) {
      this.setState({
        ready: true,
        connected: false,
        error: t(this.getLang(), 'bridgeUnavailableError'),
      })
      return
    }

    this.unsubs.push(
      bridge.on('state.changed', (snap) => {
        this.setState({ snapshot: snap, appearance: snap.appearance })
      }),
      bridge.on('appearance.changed', (app) => {
        this.setState({ appearance: app })
      }),
      bridge.on('language.changed', ({ language }) => {
        const snap = this.state.snapshot
        if (snap && snap.settings.language !== language) {
          this.setState({
            snapshot: {
              ...snap,
              settings: { ...snap.settings, language },
            },
          })
        }
      }),
      bridge.on('job.completed', (job) => {
        if (job.ok && job.kind === 'package.install') {
          this.clearNotice()
          return
        }
        if (!job.ok) {
          const unmanagedMatch = /Unmanaged file\(s\) already exist on disk and require confirmReplace:\s*(.+)$/i.exec(
            job.message,
          )
          if (unmanagedMatch) {
            const files = unmanagedMatch[1]
              .split(',')
              .map((s) => s.trim())
              .filter(Boolean)
            const detail = this.state.selectedDetail
            const lang = this.getLang()
            const text = tf(lang, 'confirmLocalOverwriteDesc', {
              pkg: detail?.id ?? files.join(', '),
              ver: '',
            })
            this.setState({
              notice: { kind: 'error', text },
              ...(detail
                ? {
                    activePlan: {
                      allowed: false,
                      blockReason: job.message,
                      requiresReplacement: true,
                      requiresOverwrite: true,
                      unmanagedFiles: files,
                      conflictingPackageId: detail.id,
                      conflictingRepo: 'local-manual',
                      originPin: {
                        pinned: false,
                        originMatches: true,
                        pinnedTier: 'local-manual',
                        pinnedFeedId: '',
                        pinnedOriginUrl: '',
                        candidateTier: detail.primaryTier,
                        candidateFeedId: detail.primaryFeedId,
                        candidateOriginUrl: detail.primarySourceUrl,
                        requiresUserConfirmation: false,
                        message: '',
                      },
                      steps: [],
                      optionalRecommendations: [],
                      warnings: [],
                      conflicts: [],
                      fileOwnershipConflicts: files,
                    },
                  }
                : {}),
            })
            return
          }
        }
        this.setState({
          notice: { kind: job.ok ? 'success' : 'error', text: job.message },
        })
      }),
      bridge.on('detail.loaded', (evt) => {
        if (!evt.requestId || evt.requestId !== this.state.detailRequestId) return
        this.detailAbort = null
        this.setState({
          ...this.mergeDetailEntry(evt.entry),
          detailLoading: false,
          detailRequestId: null,
          detailError: null,
        })
      }),
      bridge.on('detail.failed', (evt) => {
        if (!evt.requestId || evt.requestId !== this.state.detailRequestId) return
        this.detailAbort = null
        this.setState({
          detailLoading: false,
          detailRequestId: null,
          detailError: evt.error,
        })
      }),
      bridge.on('bridge.closed', () => {
        this.setState({ connected: false })
      }),
    )

    try {
      const hello = await bridge.request('bridge.hello', {})
      const snap = await bridge.request('state.get', {})
      this.setState({
        ready: true,
        connected: true,
        bridgeKind: bridge.kind,
        error: null,
        supportedMethods: hello.capabilities,
        snapshot: snap,
        appearance: snap.appearance,
      })
    } catch (err) {
      this.setState({
        ready: true,
        connected: false,
        bridgeKind: bridge.kind,
        error: tf(this.getLang(), 'bridgeConnectError', { detail: errorDetail(err) }),
      })
    }
  }

  async refreshCatalog(forceLiveScan = false): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('catalog.refresh', { forceLiveScan, forceHttpRefresh: true })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errRefreshCatalog', { detail: errorDetail(err) }) },
      })
    }
  }

  async openDetail(packageId: string, repoFullName?: string, requestedLang?: UiLanguage): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return

    this.cancelInFlightDetail()

    const existingOpen =
      this.state.selectedDetail &&
      this.state.selectedDetail.id === packageId &&
      (!repoFullName || (this.state.selectedDetail.repoFullName ?? '').toLowerCase() === repoFullName.toLowerCase())
        ? this.state.selectedDetail
        : null

    const localMatch =
      existingOpen ??
      this.state.snapshot?.catalog.find(
        (c) =>
          c.id === packageId &&
          (!repoFullName || (c.repoFullName ?? '').toLowerCase() === repoFullName.toLowerCase()),
      ) ??
      this.state.snapshot?.catalog.find((c) => c.id === packageId) ??
      null

    const requestId = `detail-${++this.detailSeq}`
    const ctrl = new AbortController()
    this.detailAbort = ctrl
    const lang = requestedLang ?? this.getLang()
    if (!existingOpen) ++this.planSeq

    this.setState({
      selectedDetail: localMatch,
      activePlan: existingOpen ? this.state.activePlan : null,
      detailLoading: true,
      detailRequestId: requestId,
      detailError: null,
    })

    try {
      const res = await bridge.request(
        'catalog.getDetail',
        {
          packageId,
          ...(repoFullName ? { repoFullName } : {}),
          lang,
          requestId,
        },
        { signal: ctrl.signal },
      )
      if (ctrl.signal.aborted || this.state.detailRequestId !== requestId) return
      if (res.loading) {
        this.setState({
          selectedDetail: res.entry,
          detailLoading: true,
        })
      } else {
        this.detailAbort = null
        this.setState({
          ...this.mergeDetailEntry(res.entry),
          detailLoading: false,
          detailRequestId: null,
          detailError: null,
        })
      }
    } catch (err) {
      if (ctrl.signal.aborted || this.state.detailRequestId !== requestId) return
      const code = (err as { code?: string } | null)?.code
      if (code === 'cancelled') return
      this.detailAbort = null
      const msg = errorDetail(err)
      this.setState({
        detailLoading: false,
        detailRequestId: null,
        detailError: msg,
        notice: { kind: 'error', text: tf(this.getLang(), 'errOpenDetail', { detail: msg }) },
      })
    }
  }

  async fetchDetailLang(targetLang: UiLanguage): Promise<void> {
    const cur = this.state.selectedDetail
    if (!cur) return
    const alreadyHas = Boolean(cur.readmeByLang?.[targetLang])
    const alreadyAttempted = Boolean(cur.attemptedReadmeLangs?.includes(targetLang))
    if (alreadyHas || alreadyAttempted) return
    await this.openDetail(cur.id, cur.repoFullName, targetLang)
  }

  async planInstall(
    packageId: string,
    opts?: {
      repoFullName?: string
      version?: string
      channel?: ReleaseChannel
      confirmOriginSwitch?: boolean
      confirmReplace?: boolean
      confirmOverwrite?: boolean
      feedId?: string
    },
  ): Promise<InstallPlan | null> {
    const bridge = getMarketBridge()
    if (!bridge) return null
    const requestId = ++this.planSeq
    try {
      const plan = await bridge.request('package.planInstall', {
        packageId,
        repoFullName: opts?.repoFullName,
        version: opts?.version,
        channel: opts?.channel,
        confirmOriginSwitch: opts?.confirmOriginSwitch,
        confirmReplace: opts?.confirmReplace,
        confirmOverwrite: opts?.confirmOverwrite,
        feedId: opts?.feedId,
      })
      if (requestId === this.planSeq) this.setState({ activePlan: plan })
      return plan
    } catch (err) {
      if (requestId === this.planSeq) {
        this.setState({
          notice: { kind: 'error', text: tf(this.getLang(), 'errPlanInstall', { detail: errorDetail(err) }) },
        })
      }
      return null
    }
  }

  async executeInstall(
    packageId: string,
    opts?: {
      repoFullName?: string
      version?: string
      channel?: ReleaseChannel
      confirmOriginSwitch?: boolean
      confirmReplace?: boolean
      confirmOverwrite?: boolean
      feedId?: string
    },
  ): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.install', {
        packageId,
        repoFullName: opts?.repoFullName,
        version: opts?.version,
        channel: opts?.channel,
        confirmOriginSwitch: opts?.confirmOriginSwitch,
        confirmReplace: opts?.confirmReplace,
        confirmOverwrite: opts?.confirmOverwrite,
        feedId: opts?.feedId,
      })
      this.setState({ activePlan: null })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errExecuteInstall', { detail: errorDetail(err) }) },
      })
    }
  }

  async uninstall(packageId: string, dllFilename?: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.uninstall', { packageId, dllFilename })
      const snap = await bridge.request('state.get', {})
      this.setState({
        snapshot: snap,
        notice: { kind: 'info', text: tf(this.getLang(), 'noticeStagedUninstall', { id: packageId }) },
      })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: formatUninstallError(this.getLang(), packageId, err) },
      })
    }
  }

  async setPluginEnabled(dllFilename: string, enabled: boolean): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.setEnabled', { dllFilename, enabled })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errSetEnabled', { detail: errorDetail(err) }) },
      })
    }
  }

  async setPackagePreferences(
    packageId: string,
    prefs: { channel?: ReleaseChannel; pinnedVersion?: string; autoStageOptOut?: boolean },
  ): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.setPreferences', { packageId, ...prefs })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errSetPreferences', { detail: errorDetail(err) }) },
      })
    }
  }

  async switchOrigin(packageId: string, feedId: string, tier: TrustTier, sourceUrl: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.switchOrigin', { packageId, feedId, tier, sourceUrl })
      const snap = await bridge.request('state.get', {})
      this.setState({
        snapshot: snap,
        notice: { kind: 'success', text: tf(this.getLang(), 'noticeOriginSwitched', { id: packageId }) },
      })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errSwitchOrigin', { detail: errorDetail(err) }) },
      })
    }
  }

  async stageAllOfficial(): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('updates.stageAllOfficial', {})
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errStageOfficial', { detail: errorDetail(err) }) },
      })
    }
  }

  async armUpdaterOnExit(armed: boolean): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('updates.armOnExit', { armed })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errArmOnExit', { detail: errorDetail(err) }) },
      })
    }
  }

  async applyNow(): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('updates.applyNow', { launchUpdaterOnExit: true })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errApplyNow', { detail: errorDetail(err) }) },
      })
    }
  }

  async cancelStaged(txId?: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('updates.cancelStaged', { txId })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errCancelStaged', { detail: errorDetail(err) }) },
      })
    }
  }

  async addFeed(id: string, name: string, url: string, expectedSha256 = ''): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('feeds.add', { id, name, url, expectedSha256 })
      const snap = await bridge.request('state.get', {})
      this.setState({
        snapshot: snap,
        notice: { kind: 'success', text: tf(this.getLang(), 'noticeFeedAdded', { name }) },
      })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errAddFeed', { detail: errorDetail(err) }) },
      })
    }
  }

  async toggleFeed(id: string, enabled: boolean): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('feeds.update', { id, enabled })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errToggleFeed', { detail: errorDetail(err) }) },
      })
    }
  }

  async removeFeed(id: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('feeds.remove', { id })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errRemoveFeed', { detail: errorDetail(err) }) },
      })
    }
  }

  async updateSettings(patch: import('./protocol').MarketMethods['settings.update']['params']): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('settings.update', patch ?? {})
      const snap = await bridge.request('state.get', {})
      this.setState({
        snapshot: snap,
        notice: { kind: 'success', text: t(this.getLang(), 'noticeSettingsSaved') },
      })
    } catch (err) {
      this.setState({
        notice: { kind: 'error', text: tf(this.getLang(), 'errSaveSettings', { detail: errorDetail(err) }) },
      })
    }
  }

  async openExternalUrl(url: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('link.open', { url }).catch(() => {})
  }

  private cleanup(): void {
    this.cancelInFlightDetail()
    for (const u of this.unsubs) u()
    this.unsubs = []
  }
}

export const marketStore = new MarketStore()

export function useMarketStore<T>(selector: (state: MarketStoreState) => T): T {
  return useSyncExternalStore(
    marketStore.subscribe,
    () => selector(marketStore.getSnapshot()),
  )
}
