import { useSyncExternalStore } from 'react'
import { getMarketBridge } from './bridge'
import type {
  CatalogEntry,
  InstallPlan,
  MarketAppearance,
  MarketBridgeClient,
  MarketSnapshot,
  ReleaseChannel,
  TrustTier,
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
  activePlan: null,
  appearance: { theme: 0, uiScale: 1 },
}

class MarketStore {
  private state: MarketStoreState = INITIAL
  private readonly listeners = new Set<() => void>()
  private unsubs: Array<() => void> = []

  getSnapshot = (): MarketStoreState => this.state

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener)
    return () => this.listeners.delete(listener)
  }

  private setState(patch: Partial<MarketStoreState>): void {
    this.state = { ...this.state, ...patch }
    for (const l of this.listeners) l()
  }

  clearNotice(): void {
    this.setState({ notice: null })
  }

  clearPlan(): void {
    this.setState({ activePlan: null })
  }

  closeDetail(): void {
    this.setState({ selectedDetail: null, activePlan: null })
  }

  async start(): Promise<void> {
    this.cleanup()
    const bridge: MarketBridgeClient | null = getMarketBridge()
    if (!bridge) {
      this.setState({ ready: true, connected: false, error: 'GakuMarket WebView2 bridge is unavailable.' })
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
        this.setState({
          notice: { kind: job.ok ? 'success' : 'error', text: job.message },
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
        error: err instanceof Error ? err.message : String(err),
      })
    }
  }

  async refreshCatalog(forceLiveScan = false): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('catalog.refresh', { forceLiveScan, forceHttpRefresh: true })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async openDetail(packageId: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    const localMatch = this.state.snapshot?.catalog.find((c) => c.id === packageId) ?? null
    this.setState({ selectedDetail: localMatch, activePlan: null })
    try {
      const detail = await bridge.request('catalog.getDetail', {
        packageId,
        lang: this.state.snapshot?.settings.language ?? 'zh-CN',
      })
      this.setState({ selectedDetail: detail })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async planInstall(
    packageId: string,
    opts?: { version?: string; channel?: ReleaseChannel; confirmOriginSwitch?: boolean; feedId?: string },
  ): Promise<InstallPlan | null> {
    const bridge = getMarketBridge()
    if (!bridge) return null
    try {
      const plan = await bridge.request('package.planInstall', {
        packageId,
        version: opts?.version,
        channel: opts?.channel,
        confirmOriginSwitch: opts?.confirmOriginSwitch,
        feedId: opts?.feedId,
      })
      this.setState({ activePlan: plan })
      return plan
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
      return null
    }
  }

  async executeInstall(
    packageId: string,
    opts?: { version?: string; channel?: ReleaseChannel; confirmOriginSwitch?: boolean; feedId?: string },
  ): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.install', {
        packageId,
        version: opts?.version,
        channel: opts?.channel,
        confirmOriginSwitch: opts?.confirmOriginSwitch,
        feedId: opts?.feedId,
      })
      this.setState({ activePlan: null })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async uninstall(packageId: string, dllFilename?: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.uninstall', { packageId, dllFilename })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap, notice: { kind: 'info', text: `Staged uninstall for ${packageId}` } })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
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
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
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
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async switchOrigin(packageId: string, feedId: string, tier: TrustTier, sourceUrl: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('package.switchOrigin', { packageId, feedId, tier, sourceUrl })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap, notice: { kind: 'success', text: `Switched pinned origin for ${packageId}` } })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async stageAllOfficial(): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('updates.stageAllOfficial', {})
  }

  async armUpdaterOnExit(armed: boolean): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('updates.armOnExit', { armed })
    const snap = await bridge.request('state.get', {})
    this.setState({ snapshot: snap })
  }

  async applyNow(): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('updates.applyNow', { launchUpdaterOnExit: true })
  }

  async cancelStaged(txId?: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('updates.cancelStaged', { txId })
    const snap = await bridge.request('state.get', {})
    this.setState({ snapshot: snap })
  }

  async addFeed(id: string, name: string, url: string, expectedSha256 = ''): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('feeds.add', { id, name, url, expectedSha256 })
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap, notice: { kind: 'success', text: `Added feed ${name}` } })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async toggleFeed(id: string, enabled: boolean): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('feeds.update', { id, enabled })
    const snap = await bridge.request('state.get', {})
    this.setState({ snapshot: snap })
  }

  async removeFeed(id: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('feeds.remove', { id })
    const snap = await bridge.request('state.get', {})
    this.setState({ snapshot: snap })
  }

  async updateSettings(patch: import('./protocol').MarketMethods['settings.update']['params']): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    try {
      await bridge.request('settings.update', patch ?? {})
      const snap = await bridge.request('state.get', {})
      this.setState({ snapshot: snap, notice: { kind: 'success', text: 'Settings saved' } })
    } catch (err) {
      this.setState({ notice: { kind: 'error', text: err instanceof Error ? err.message : String(err) } })
    }
  }

  async openExternalUrl(url: string): Promise<void> {
    const bridge = getMarketBridge()
    if (!bridge) return
    await bridge.request('link.open', { url }).catch(() => {})
  }

  private cleanup(): void {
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
