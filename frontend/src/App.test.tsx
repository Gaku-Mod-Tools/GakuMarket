import { act, fireEvent, render, screen, waitFor } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { beforeEach, describe, expect, it, vi } from 'vitest'
import App from './App'
import { MockMarketBridgeClient, setMarketBridge } from './bridge'
import { Alert, AlertDescription } from './components/ui/alert'
import { Badge } from './components/ui/badge'
import { cn } from './lib/utils'

describe('GakuMarket UI', () => {
  let mockBridge: MockMarketBridgeClient

  beforeEach(() => {
    mockBridge = new MockMarketBridgeClient()
    setMarketBridge(mockBridge)
  })

  it('preserves text-primary-foreground when merged with custom text-gaku-* font sizes', () => {
    const merged = cn('bg-primary text-primary-foreground hover:bg-primary/90', 'h-7 px-2.5 text-gaku-xs')
    expect(merged).toContain('text-primary-foreground')
    expect(merged).toContain('text-gaku-xs')
  })

  it('syncs both data-theme and data-gaku-theme for light themes and uses high-contrast warning text', async () => {
    mockBridge = new MockMarketBridgeClient({
      appearance: { theme: 2, uiScale: 1 },
      stagedOperations: [
        {
          txId: 'tx-1',
          packageId: 'gaku.motion',
          kind: 'plugin',
          action: 'update',
          targetVersion: '0.8.0',
          requiresCoreUpdater: false,
          verifyOfficialSignature: false,
          fileCount: 1,
        },
      ],
    })
    setMarketBridge(mockBridge)

    render(<App />)
    await waitFor(() => {
      expect(screen.getByTestId('unreviewed-warning-banner')).toBeInTheDocument()
    })

    expect(document.documentElement.dataset.theme).toBe('paper')
    expect(document.documentElement.dataset.gakuTheme).toBe('paper')
    expect(screen.getByTestId('unreviewed-warning-banner')).toHaveClass('text-foreground')
    expect(screen.getByTestId('tab-installed-pending-badge')).toHaveClass('text-foreground')

    const { container } = render(
      <>
        <Alert variant="warning">
          <AlertDescription>Warning text</AlertDescription>
        </Alert>
        <Badge variant="warning">Warning badge</Badge>
      </>,
    )
    expect(container.querySelector('[role="alert"]')).toHaveClass('text-foreground')
    expect(container.querySelector('span')).toHaveClass('text-foreground')
  })

  it('renders discover catalog with trust badges, withdrawn alert, and disabled no-release button', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion')).toBeInTheDocument()
    })

    const heading = screen.getByRole('heading', { level: 1 })
    expect(heading).toHaveTextContent('插件市场')
    expect(heading).toHaveClass('text-gaku-title', 'font-semibold', 'leading-tight', 'tracking-tight')
    expect(heading.previousElementSibling).toBeNull()
    expect(screen.queryByText(/Loader v/)).not.toBeInTheDocument()
    expect(screen.queryByTestId('filter-tag')).not.toBeInTheDocument()
    expect(screen.getByTestId('tab-discover')).toHaveClass('text-primary-foreground', 'text-gaku-xs')
    expect(screen.getByTestId('install-btn-gaku.motion')).toHaveClass('text-primary-foreground', 'text-gaku-xs')

    expect(screen.getByTestId('unreviewed-warning-banner')).toBeInTheDocument()
    expect(screen.queryByTestId('withdrawn-alert-legacy.unsafe-cam')).not.toBeInTheDocument()
    expect(screen.getByTestId('install-btn-legacy.unsafe-cam')).not.toBeDisabled()
    expect(screen.getByTestId('no-release-community.wip-pose')).toBeInTheDocument()
    expect(screen.getByTestId('install-btn-community.wip-pose')).toBeDisabled()

    // Card displays left icon, maintainer + community/compatibility/unreviewed badges, description, top-right actions, and bottom version + outline update badge
    const motionIconImg = screen.getByTestId('card-icon-gaku.motion').querySelector('img')
    expect(motionIconImg).toBeInTheDocument()
    expect(motionIconImg?.getAttribute('src')).toContain('%23e5e7eb') // dark theme icon variant
    expect(screen.getByTestId('card-icon-community.wip-pose').querySelector('img')).toBeNull() // fallback SVG icon

    expect(screen.getByTestId('channel-badge-gakuloader.core')).toHaveTextContent('社区')
    expect(screen.getByTestId('compat-badge-gakuloader.core')).toHaveTextContent('兼容')
    expect(screen.getByTestId('compat-badge-gakuloader.core')).toHaveAttribute('title', expect.stringContaining('Registry'))

    expect(screen.queryByTestId('channel-badge-gaku.motion')).not.toBeInTheDocument()
    expect(screen.getByTestId('card-maintainer-gaku.motion')).toHaveTextContent('crested-ezios')
    expect(screen.getByTestId('compat-badge-gaku.motion')).toHaveTextContent('兼容')
    expect(screen.getByTestId('compat-badge-gaku.motion')).toHaveAttribute('title', expect.stringContaining('Manifest'))
    expect(screen.getByTestId('update-badge-gaku.motion')).toHaveTextContent('有可用更新')
    expect(screen.getByTestId('card-version-gaku.motion').parentElement).toContainElement(
      screen.getByTestId('update-badge-gaku.motion'),
    )

    expect(screen.getByTestId('compat-badge-legacy.unsafe-cam')).toHaveTextContent('冲突')
    expect(screen.queryByTestId('channel-badge-community.wip-pose')).not.toBeInTheDocument()
    expect(screen.getByTestId('unreviewed-badge-community.wip-pose')).toHaveTextContent('未审核')
    expect(screen.getByTestId('card-version-community.wip-pose')).toHaveTextContent('v0.1.0+gaku1')
    expect(screen.getByTestId('catalog-card-gaku.motion')).not.toHaveTextContent('#dance')
    expect(screen.getByTestId('catalog-card-gaku.motion')).not.toHaveTextContent('gaku.motion')

    // Detail modal removes residual "official" / "官方认证" labels and manual README language buttons
    fireEvent.click(screen.getByTestId('detail-btn-gakuloader.core'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
    })
    expect(screen.getByTestId('detail-modal')).not.toHaveTextContent(/官方认证|\bofficial\b/i)
    expect(screen.queryByTestId('readme-lang-ja')).not.toBeInTheDocument()
    fireEvent.click(screen.getByTestId('close-detail-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('detail-modal')).not.toBeInTheDocument()
    })

    // Channel filter ("社区" / "第三方") & sort Base UI Select controls work
    const user = userEvent.setup()
    await user.click(screen.getByTestId('filter-channel'))
    await waitFor(() => {
      expect(screen.getByRole('option', { name: '社区' })).toBeInTheDocument()
      expect(screen.getByRole('option', { name: '第三方' })).toBeInTheDocument()
    })
    await user.click(screen.getByRole('option', { name: '社区' }))
    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gakuloader.core')).toBeInTheDocument()
      expect(screen.queryByTestId('catalog-card-gaku.motion')).not.toBeInTheDocument()
    })
    await user.click(screen.getByTestId('filter-channel'))
    await waitFor(() => {
      expect(screen.getByRole('option', { name: '全部渠道' })).toBeInTheDocument()
    })
    await user.click(screen.getByRole('option', { name: '全部渠道' }))
    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion')).toBeInTheDocument()
    })

    // Opt-out of unreviewed GitHub discovered repos
    fireEvent.click(screen.getByTestId('toggle-hide-unreviewed'))
    await waitFor(() => {
      expect(screen.queryByTestId('catalog-card-community.wip-pose')).not.toBeInTheDocument()
    })
  })

  it('supports same-ID fork coexistence, A+fork.B version display, sorting, and cross-repo replacement prompt', async () => {
    const forkMock = new MockMarketBridgeClient()
    const snap = await forkMock.request('state.get', {})
    const motion = snap.catalog.find((c) => c.id === 'gaku.motion')!
    const forkBridge = new MockMarketBridgeClient({
      catalog: [
        motion,
        {
          ...motion,
          entryKey: 'gaku.motion#54yq/gakumotion',
          repoFullName: '54yq/GakuMotion',
          maintainers: ['54yq'],
          repositoryUrl: 'https://github.com/54yq/GakuMotion',
          primaryTier: 'github-discovered',
          primaryFeedId: 'github-snapshot',
          primarySourceUrl: 'https://github.com/54yq/GakuMotion',
          distributionChannel: 'author',
          reviewStatus: 'unreviewed',
          unreviewed: true,
          addedAtUtc: '2026-12-02T00:00:00Z',
          pushedAtUtc: '2026-12-02T08:00:00Z',
          effectiveUpdatedAtUtc: '2026-12-02T08:00:00Z',
          upstream: {
            repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
            relationship: 'fork',
            authors: ['crested-ezios'],
          },
          releases: [
            {
              version: '1.0.0',
              prerelease: false,
              publishedAtUtc: '2026-12-02T08:00:00Z',
              downloadUrl: 'https://github.com/54yq/GakuMotion/releases/download/v1.0.0/GakuMotion.zip',
              assetName: 'GakuMotion.zip',
              sha256: '1111',
              hasSignature: false,
              releaseNotes: '',
              sizeBytes: 1000,
            },
          ],
        },
      ],
    })
    setMarketBridge(forkBridge)

    render(<App />)
    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion#54yq/gakumotion')).toBeInTheDocument()
      expect(screen.getByTestId('catalog-card-gaku.motion#gaku-mod-tools/gakumotion')).toBeInTheDocument()
    })

    // Fork without +build metadata displays as A+fork.B
    expect(screen.getByTestId('card-version-gaku.motion#54yq/gakumotion')).toHaveTextContent('v0.8.0+fork.1.0.0')
    expect(screen.getByTestId('card-maintainer-gaku.motion#54yq/gakumotion')).toHaveTextContent('54yq')

    // Default sort puts 54yq/GakuMotion (2026-12-02) before Gaku-Mod-Tools/GakuMotion (2026-11-29)
    const cards = document.querySelectorAll('[data-entry-key]')
    expect(cards[0].getAttribute('data-entry-key')).toBe('gaku.motion#54yq/gakumotion')

    // Installing conflicting fork triggers replacement confirmation instead of silent cross-repo update
    fireEvent.click(screen.getByTestId('install-btn-gaku.motion#54yq/gakumotion'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-replace-install-btn')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('confirm-replace-install-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('tab-installed-pending-badge')).toHaveTextContent('1')
    })
  })

  it('shows Origin Pinning confirmation in detail modal and allows explicit switch', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('detail-btn-gaku.motion')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('detail-btn-gaku.motion'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('detail-install-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-origin-switch-btn')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('confirm-origin-switch-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('header-pending-badge')).not.toBeInTheDocument()
      expect(screen.getByTestId('tab-installed-pending-badge')).toHaveTextContent('1')
    })
  })

  it('supports simplified installed tab with Loader version, auto-cache Switch, check updates, per-row update, and system plugin uninstall', async () => {
    const requestSpy = vi.spyOn(mockBridge, 'request')
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('tab-installed')).toHaveTextContent('已安装')
      expect(screen.getByTestId('tab-settings')).toHaveTextContent('订阅源')
    })

    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('loader-core-card')).toBeInTheDocument()
      expect(screen.getByTestId('magpie-autostage-card')).toBeInTheDocument()
    })

    expect(screen.getByTestId('loader-core-card')).toHaveTextContent('Loader 版本：v1.2.0')
    expect(screen.getByTestId('loader-core-card')).not.toHaveTextContent('ABI v')
    expect(screen.getByTestId('magpie-autostage-card')).toHaveTextContent('自动缓存')
    expect(screen.queryByTestId('stage-all-official-btn')).not.toBeInTheDocument()
    expect(screen.queryByTestId('staging-queue-card')).not.toBeInTheDocument()
    expect(screen.queryByTestId('enable-toggle-GakuMotion.dll')).not.toBeInTheDocument()

    // Base UI Switch toggles auto-cache setting
    const autoSwitch = screen.getByTestId('toggle-autostage')
    expect(autoSwitch).toHaveAttribute('role', 'switch')
    fireEvent.click(autoSwitch)
    await waitFor(() => {
      expect(requestSpy).toHaveBeenCalledWith('settings.update', { autoStageOfficial: false })
    })

    // Check updates button triggers catalog.refresh
    fireEvent.click(screen.getByTestId('check-updates-btn'))
    await waitFor(() => {
      expect(requestSpy).toHaveBeenCalledWith('catalog.refresh', { forceLiveScan: false, forceHttpRefresh: true })
    })

    // Non-loader plugins including system plugin gaku.market keep uninstall button
    expect(screen.getByTestId('uninstall-btn-gaku.market')).toBeInTheDocument()
    expect(screen.getByTestId('installed-update-badge-gaku.motion')).toHaveTextContent('有可用更新')
    expect(screen.getByTestId('installed-update-btn-gaku.motion')).toBeInTheDocument()

    // Uninstall requires confirmation with target, UserData preservation, and irreversibility
    fireEvent.click(screen.getByTestId('uninstall-btn-gaku.motion'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-uninstall-dialog')).toBeInTheDocument()
    })
    expect(screen.getByTestId('confirm-uninstall-dialog')).toHaveTextContent('GakuMotion')
    expect(screen.getByTestId('confirm-uninstall-dialog')).toHaveTextContent('UserData/')
    expect(screen.getByTestId('confirm-uninstall-dialog')).toHaveTextContent('无法撤销')

    fireEvent.click(screen.getByTestId('cancel-uninstall-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('confirm-uninstall-dialog')).not.toBeInTheDocument()
    })
    expect(requestSpy).not.toHaveBeenCalledWith('package.uninstall', expect.anything())

    fireEvent.click(screen.getByTestId('uninstall-btn-gaku.motion'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-uninstall-btn')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('confirm-uninstall-btn'))
    await waitFor(() => {
      expect(requestSpy).toHaveBeenCalledWith('package.uninstall', {
        packageId: 'gaku.motion',
        dllFilename: 'GakuMotion.dll',
      })
    })
  })

  it('supports settings tab without language selector, feed delete confirmation, and host-driven i18n sync', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('tab-settings')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('tab-settings'))
    await waitFor(() => {
      expect(screen.getByTestId('pat-security-note')).toBeInTheDocument()
      expect(screen.getByTestId('custom-feeds-card')).toBeInTheDocument()
    })
    expect(screen.queryByTestId('language-select')).not.toBeInTheDocument()

    // Existing feed delete button has aria-label and requires confirmation
    const removeSeedBtn = screen.getByTestId('remove-feed-team.mirror')
    expect(removeSeedBtn).toHaveAttribute('aria-label')
    fireEvent.click(removeSeedBtn)
    await waitFor(() => {
      expect(screen.getByTestId('confirm-remove-feed-dialog')).toBeInTheDocument()
    })
    expect(screen.getByTestId('confirm-remove-feed-dialog')).toHaveTextContent('Team Community Feed')
    expect(screen.getByTestId('confirm-remove-feed-dialog')).toHaveTextContent('https://example.com/gakumas/feed.json')
    fireEvent.click(screen.getByTestId('cancel-remove-feed-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('confirm-remove-feed-dialog')).not.toBeInTheDocument()
    })
    expect(screen.getByTestId('remove-feed-team.mirror')).toBeInTheDocument()

    fireEvent.click(screen.getByTestId('remove-feed-team.mirror'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-remove-feed-btn')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('confirm-remove-feed-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('remove-feed-team.mirror')).not.toBeInTheDocument()
    })

    fireEvent.change(screen.getByTestId('new-feed-id'), { target: { value: 'custom.test' } })
    fireEvent.change(screen.getByTestId('new-feed-name'), { target: { value: 'Custom Test' } })
    fireEvent.change(screen.getByTestId('new-feed-url'), { target: { value: 'https://example.com/custom.json' } })
    fireEvent.click(screen.getByTestId('add-feed-btn'))

    await waitFor(() => {
      expect(screen.getByTestId('remove-feed-custom.test')).toBeInTheDocument()
    })

    // Host switches language to Traditional Chinese
    act(() => {
      mockBridge.simulateHostLanguageChange('zh-TW')
    })
    await waitFor(() => {
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('插件市場')
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('發現插件')
      expect(screen.getByTestId('proxy-mode-select')).toHaveTextContent('系統代理')
    })

    // Host switches language to English
    act(() => {
      mockBridge.simulateHostLanguageChange('en')
    })
    await waitFor(() => {
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('Plugin Marketplace')
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('Discover')
      expect(screen.getByTestId('tab-installed')).toHaveTextContent('Installed')
      expect(screen.getByTestId('tab-settings')).toHaveTextContent('Feeds')
    })

    // Host switches language to Japanese
    act(() => {
      mockBridge.simulateHostLanguageChange('ja')
    })
    await waitFor(() => {
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('プラグインマーケット')
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('プラグイン検索')
      expect(screen.getByTestId('proxy-mode-select')).toHaveTextContent('システムプロキシ')
    })
  })

  it('shows async detail loading skeleton, cancels on close/ESC, and follows host language automatically', async () => {
    mockBridge.setDetailDelayMs(80)
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('detail-btn-gakuloader.core')).toBeInTheDocument()
    })

    // 1. Open detail while async loading -> shows progress bar and skeleton immediately
    fireEvent.click(screen.getByTestId('detail-btn-gakuloader.core'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
      expect(screen.getByTestId('detail-progress-bar')).toBeInTheDocument()
      expect(screen.getByTestId('detail-docs-loading')).toBeInTheDocument()
    })

    // 2. Exit via ESC mid-load -> closes immediately and sends catalog.cancelDetail
    fireEvent.keyDown(window, { key: 'Escape' })
    await waitFor(() => {
      expect(screen.queryByTestId('detail-modal')).not.toBeInTheDocument()
    })
    expect(mockBridge.cancelledDetailRequests.length).toBeGreaterThanOrEqual(1)

    // 3. Re-open and wait for detail.loaded -> renders README without manual language selector
    mockBridge.requestedDetailLangs = []
    fireEvent.click(screen.getByTestId('detail-btn-gakuloader.core'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-docs-content')).toBeInTheDocument()
    })
    expect(mockBridge.requestedDetailLangs).toContain('zh-CN')
    expect(screen.queryByTestId('readme-lang-ja')).not.toBeInTheDocument()

    // Host switches language to Japanese -> automatically fetches Japanese README
    act(() => {
      mockBridge.simulateHostLanguageChange('ja')
    })
    await waitFor(() => {
      expect(mockBridge.requestedDetailLangs).toContain('ja')
    })
    await waitFor(() => {
      expect(screen.getByTestId('detail-docs-content')).toHaveTextContent('ネイティブプラグインホスト')
    })

    // Host switches language to zh-TW (missing in mock gakuloader.core readmeByLang) -> shows fallback notice
    act(() => {
      mockBridge.simulateHostLanguageChange('zh-TW')
    })
    await waitFor(() => {
      expect(screen.getByTestId('readme-fallback-notice')).toBeInTheDocument()
    })
  })
})
