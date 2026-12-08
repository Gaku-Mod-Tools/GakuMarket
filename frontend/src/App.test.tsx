import { act, fireEvent, render, screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { beforeEach, describe, expect, it, vi } from 'vitest'
import App from './App'
import { MockMarketBridgeClient, setMarketBridge } from './bridge'
import { MarkdownView } from './components/MarkdownView'
import { Alert, AlertDescription } from './components/ui/alert'
import { Badge } from './components/ui/badge'
import {
  comparePackageVersion,
  compareSemVer,
  formatVersionWithRevision,
  hasPackageUpdate,
  resolveEntryCompatibility,
} from './lib/catalogUtils'
import { cn } from './lib/utils'
import { marketStore } from './store'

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
    expect(screen.getByTestId('restart-pending-notice')).toHaveTextContent('重启游戏后生效。')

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

  it.each([
    [true, '正常退出游戏，等待更新完成后再启动。'],
    [false, '安装 GakuUpdater 后，退出游戏以应用加载器更新。'],
  ])('shows the next step for a staged Loader update (updater present: %s)', async (updaterPresent, instructions) => {
    const initial = await mockBridge.request('state.get', {})
    setMarketBridge(new MockMarketBridgeClient({
      host: { ...initial.host, updaterPresent },
      stagedOperations: [{
        txId: 'tx-loader',
        packageId: 'gakuloader.core',
        kind: 'loader',
        action: 'update',
        targetVersion: '1.2.1',
        requiresCoreUpdater: true,
        fileCount: 2,
      }],
    }))

    render(<App />)
    const notice = await screen.findByTestId('restart-pending-notice')
    expect(notice).toHaveTextContent('已暂存 1 项更改')
    expect(notice).toHaveTextContent(instructions)
    fireEvent.click(screen.getByTestId('tab-installed'))
    expect(await screen.findByTestId('loader-core-card')).toHaveTextContent('待重启')
    expect(notice).toBeVisible()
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
    expect(screen.getByTestId('unreviewed-badge-community.wip-pose')).toHaveAttribute(
      'title',
      '当前插件未经过社区测试，不提供兼容性保障',
    )
    expect(screen.getByTestId('unconfirmed-badge-moddir.camera-preset')).toHaveTextContent('未确认')
    expect(screen.getByTestId('unconfirmed-badge-moddir.camera-preset')).toHaveAttribute(
      'title',
      '该项目提及 GakuLoader，但未发现标准插件声明，可能是旧版 GakuLoader 插件或其他相关项目，尚未确认兼容性。',
    )
    expect(screen.getByTestId('card-version-community.wip-pose')).toHaveTextContent('v0.1.0+gaku1')
    expect(screen.getByTestId('catalog-card-gaku.motion')).not.toHaveTextContent('#dance')
    expect(screen.getByTestId('catalog-card-gaku.motion')).not.toHaveTextContent('gaku.motion')

    // Detail modal removes residual "official" / "官方认证" labels, #tags, and manual README language buttons
    fireEvent.click(screen.getByTestId('detail-btn-gakuloader.core'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
    })
    expect(screen.getByTestId('detail-modal')).not.toHaveTextContent(/官方认证|\bofficial\b/i)
    expect(screen.getByTestId('detail-modal')).not.toHaveTextContent('#loader')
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

    // Result type filters live in Settings ("设置") and default to first 3 checked
    expect(screen.queryByTestId('toggle-hide-unreviewed')).not.toBeInTheDocument()
    fireEvent.click(screen.getByTestId('tab-settings'))
    await waitFor(() => {
      expect(screen.getByTestId('result-types-card')).toBeInTheDocument()
    })
    expect(screen.getByTestId('result-type-reviewed')).toBeChecked()
    expect(screen.getByTestId('result-type-unreviewed-plugin')).toBeChecked()
    expect(screen.getByTestId('result-type-potential-compatible')).toBeChecked()
    expect(screen.getByTestId('result-type-other-mod')).not.toBeChecked()
    fireEvent.click(screen.getByTestId('result-type-unreviewed-plugin'))
    fireEvent.click(screen.getByTestId('tab-discover'))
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
          allSources: [],
          releases: [
            {
              version: '1.0.0',
              prerelease: false,
              publishedAtUtc: '2026-12-02T08:00:00Z',
              downloadUrl: 'https://github.com/54yq/GakuMotion/releases/download/v1.0.0/GakuMotion.zip',
              assetName: 'GakuMotion.zip',
              sha256: '1111',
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
      expect(screen.getByTestId('restart-pending-notice')).toHaveTextContent('重启游戏后生效。')
      expect(screen.queryByTestId('action-notice')).not.toBeInTheDocument()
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
      expect(screen.getByTestId('tab-settings')).toHaveTextContent('设置')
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
      expect(screen.getByTestId('tab-settings')).toHaveTextContent('Settings')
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

  it('compares SemVer + revision accurately (null vs 0 vs 1, prerelease, and subVersion ignored)', () => {
    expect(compareSemVer('0.9.0-beta.1', '0.9.0-beta.2')).toBe(-1)
    expect(compareSemVer('0.9.0-beta.2', '0.9.0-beta.10')).toBe(-1)
    expect(compareSemVer('0.9.0-beta.10', '0.9.0')).toBe(-1)
    expect(compareSemVer('0.2.0+build1', '0.2.0+build2')).toBe(0)

    // Unknown revision on either side never triggers update when SemVer matches
    expect(comparePackageVersion('0.2.0', null, '0.2.0', 1)).toBe(0)
    expect(comparePackageVersion('0.2.0', undefined, '0.2.0', 1)).toBe(0)
    expect(comparePackageVersion('0.2.0', 0, '0.2.0', null)).toBe(0)
    expect(comparePackageVersion('0.2.0', 0, '0.2.0', undefined)).toBe(0)
    expect(comparePackageVersion('0.2', 0, '0.2', 1)).toBe(0)
    expect(comparePackageVersion('0.02.0', 0, '0.2.0', 1)).toBe(0)
    expect(comparePackageVersion('development', 0, 'development', 1)).toBe(0)
    expect(comparePackageVersion('1.0.0', 0, '4294967296.0.0', 1)).toBe(0)
    expect(
      hasPackageUpdate({
        sameOrigin: true,
        currentVersion: '0.2.0',
        currentRevision: null,
        candidateVersion: '0.2.0',
        candidateRevision: 1,
      }),
    ).toBe(false)

    // Explicit revision 0 vs 1 triggers update only on same origin
    expect(comparePackageVersion('0.2.0', 0, '0.2.0', 0)).toBe(0)
    expect(comparePackageVersion('0.2.0', 0, '0.2.0', 1)).toBe(-1)
    expect(comparePackageVersion('0.2.0', 1, '0.2.0', 0)).toBe(1)
    expect(
      hasPackageUpdate({
        sameOrigin: true,
        currentVersion: '0.2.0',
        currentRevision: 0,
        candidateVersion: '0.2.0',
        candidateRevision: 1,
      }),
    ).toBe(true)
    expect(
      hasPackageUpdate({
        sameOrigin: false,
        currentVersion: '0.2.0',
        currentRevision: 0,
        candidateVersion: '0.2.0',
        candidateRevision: 1,
      }),
    ).toBe(false)

    // Higher SemVer wins over lower revision; lower SemVer never updates
    expect(
      hasPackageUpdate({
        sameOrigin: true,
        currentVersion: '0.2.0',
        currentRevision: 5,
        candidateVersion: '0.3.0',
        candidateRevision: 0,
      }),
    ).toBe(true)
    expect(
      hasPackageUpdate({
        sameOrigin: true,
        currentVersion: '0.3.0',
        currentRevision: 0,
        candidateVersion: '0.2.0',
        candidateRevision: 5,
      }),
    ).toBe(false)

    expect(formatVersionWithRevision('0.2.0', null)).toBe('v0.2.0')
    expect(formatVersionWithRevision('0.2.0', 0)).toBe('v0.2.0')
    expect(formatVersionWithRevision('0.2.0', 0, { showZero: true })).toBe('v0.2.0 (r0)')
    expect(formatVersionWithRevision('v0.2.0', 1)).toBe('v0.2.0 (r1)')
  })

  it('handles revision updates for Loader and ignores subVersion or null revision in UI', async () => {
    const seed = await mockBridge.request('state.get', {})
    const loaderEntry = seed.catalog.find((c) => c.id === 'gakuloader.core')!
    const motionEntry = seed.catalog.find((c) => c.id === 'gaku.motion')!
    const revBridge = new MockMarketBridgeClient({
      host: {
        ...seed.host,
        loaderVersion: '1.3.0',
      },
      catalog: [
        {
          ...loaderEntry,
          allSources: [],
          releases: [
            {
              ...loaderEntry.releases[0],
              version: '1.3.0',
              revision: 1,
              releaseTag: 'v1.3.0-r1',
            },
          ],
        },
        {
          ...motionEntry,
          allSources: [],
          releases: [
            {
              ...motionEntry.releases[0],
              version: '0.8.0',
              revision: 1,
            },
          ],
        },
      ],
      receipts: {
        'gakuloader.core': {
          schema: 'gakuloader-receipt/1',
          packageId: 'gakuloader.core',
          kind: 'loader',
          version: '1.3.0',
          revision: 0,
          originTier: 'official',
          originFeedId: 'official',
          originUrl: loaderEntry.primarySourceUrl,
          repoFullName: 'Gaku-Mod-Tools/GakuLoader',
          repositoryUrl: loaderEntry.repositoryUrl,
          channel: 'stable',
          pinnedVersion: '',
          installedAtUtc: '2026-12-01T09:00:00Z',
          sha256: 'dead00',
          entryDll: '',
          auxiliaryDlls: [],
          ownedFiles: ['version.dll'],
          autoStaged: false,
        },
        'gaku.motion': {
          ...seed.receipts['gaku.motion'],
          version: '0.8.0',
          revision: null,
        },
      },
      localPlugins: [
        {
          ...seed.localPlugins.find((x) => x.pluginId === 'gaku.motion')!,
          version: '0.8.0',
          revision: null,
          subVersion: 'hotfix1',
        },
      ],
    })
    setMarketBridge(revBridge)

    render(<App />)
    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gakuloader.core')).toBeInTheDocument()
    })

    // DiscoverView: Loader shows revision update; GakuMotion with null receipt revision does NOT show update
    expect(screen.getByTestId('update-badge-gakuloader.core')).toBeInTheDocument()
    expect(screen.getByTestId('card-version-gakuloader.core')).toHaveTextContent('v1.3.0 (r1)')
    expect(screen.queryByTestId('update-badge-gaku.motion')).not.toBeInTheDocument()
    expect(screen.queryByTestId('install-btn-gaku.motion')).not.toBeInTheDocument()

    // InstalledView: Loader shows v1.3.0 (r0) -> v1.3.0 (r1); GakuMotion displays subVersion but has no update
    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('loader-core-card')).toBeInTheDocument()
    })
    expect(screen.getByTestId('loader-core-card')).toHaveTextContent('Loader 版本：v1.3.0 (r0)')
    expect(screen.getByTestId('loader-update-badge')).toHaveTextContent('有可用更新: v1.3.0 (r1)')
    expect(screen.getByTestId('stage-loader-update-btn')).not.toBeDisabled()
    expect(screen.getByTestId('installed-plugins-list')).toHaveTextContent('v0.8.0 (hotfix1)')
    expect(screen.queryByTestId('installed-update-badge-gaku.motion')).not.toBeInTheDocument()
    expect(screen.queryByTestId('installed-update-btn-gaku.motion')).not.toBeInTheDocument()
  })

  it('suppresses equal and older releases, and labels an explicitly pinned older release as a downgrade', async () => {
    const user = userEvent.setup()
    const seed = await mockBridge.request('state.get', {})
    const loader = seed.catalog.find((c) => c.id === 'gakuloader.core')!
    const motion = seed.catalog.find((c) => c.id === 'gaku.motion')!
    const receipt = seed.receipts[motion.id]
    const stable = { ...motion.releases[0], version: '0.1.1', releaseTag: 'v0.1.1' }
    const rc = { ...motion.releases[1], version: '0.2.0-rc.2', releaseTag: 'v0.2.0-rc.2' }
    const newerRc = { ...rc, version: '0.2.0-rc.3', releaseTag: 'v0.2.0-rc.3' }
    mockBridge = new MockMarketBridgeClient({
      host: { ...seed.host, loaderVersion: loader.releases[0].version },
      catalog: [loader, {
        ...motion,
        releases: [newerRc, stable],
        allSources: [
          { ...motion.allSources[0], releases: [newerRc, stable] },
          { ...motion.allSources[1], feedId: receipt.originFeedId, releases: [rc, stable] },
        ],
      }],
      receipts: { [motion.id]: { ...receipt, version: rc.version, channel: 'prerelease' } },
      localPlugins: seed.localPlugins
        .filter((lp) => lp.pluginId === motion.id)
        .map((lp) => ({ ...lp, version: rc.version })),
    })
    setMarketBridge(mockBridge)
    const requestSpy = vi.spyOn(mockBridge, 'request')
    render(<App />)

    await waitFor(() => expect(screen.getByTestId('card-version-gaku.motion')).toHaveTextContent('v0.2.0-rc.2'))
    expect(screen.queryByTestId('install-btn-gaku.motion')).not.toBeInTheDocument()
    expect(screen.queryByTestId('install-btn-gakuloader.core')).not.toBeInTheDocument()

    fireEvent.click(screen.getByTestId('tab-installed'))
    expect(screen.queryByTestId('stage-loader-update-btn')).not.toBeInTheDocument()
    expect(screen.queryByTestId('installed-update-btn-gaku.motion')).not.toBeInTheDocument()
    fireEvent.click(screen.getByTestId('tab-discover'))
    fireEvent.click(screen.getByTestId('detail-btn-gaku.motion'))
    expect(screen.getByTestId('detail-channel-select')).toHaveTextContent('预发布版')
    expect(screen.queryByTestId('detail-install-btn')).not.toBeInTheDocument()

    await user.click(screen.getByTestId('detail-channel-select'))
    await user.click(await screen.findByRole('option', { name: '稳定版' }))
    expect(screen.getByTestId('detail-version')).toHaveTextContent('v0.1.1')
    expect(screen.getByTestId('detail-installed-version')).toHaveTextContent('v0.2.0-rc.2')
    expect(screen.queryByTestId('detail-install-btn')).not.toBeInTheDocument()
    expect(requestSpy).not.toHaveBeenCalledWith('package.planInstall', expect.anything())

    await user.click(screen.getByTestId('detail-version-select'))
    await user.click(await screen.findByRole('option', { name: 'v0.1.1' }))
    const downgrade = screen.getByTestId('detail-install-btn')
    expect(downgrade).toHaveTextContent('降级')
    await user.click(downgrade)
    expect(await screen.findByTestId('install-plan-panel')).toHaveTextContent('v0.1.1 (降级)')
    expect(requestSpy).toHaveBeenCalledWith('package.planInstall', expect.objectContaining({
      packageId: motion.id, version: '0.1.1', channel: 'stable',
    }))
  })

  it('displays companion components distinctly in Discover, DetailModal, and InstalledView without enable switches', async () => {
    const requestSpy = vi.spyOn(mockBridge, 'request')
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.burst-bridge')).toBeInTheDocument()
    })

    // DiscoverView shows component badge and revision version
    expect(screen.getByTestId('kind-badge-gaku.burst-bridge')).toHaveTextContent('伴生组件')
    expect(screen.getByTestId('card-version-gaku.burst-bridge')).toHaveTextContent('v0.2.0 (r1)')
    expect(screen.getByTestId('update-badge-gaku.burst-bridge')).toHaveTextContent('有可用更新')

    // DetailModal shows component badge
    fireEvent.click(screen.getByTestId('detail-btn-gaku.burst-bridge'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
    })
    expect(screen.getByTestId('detail-kind-badge')).toHaveTextContent('伴生组件')
    expect(screen.getByTestId('detail-version')).toHaveTextContent('v0.2.0 (r1)')
    fireEvent.click(screen.getByTestId('close-detail-btn'))

    // InstalledView renders GakuBurstBridge in companion components section with no enable/disable switch
    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('installed-components-section')).toBeInTheDocument()
    })
    const compRow = screen.getByTestId('installed-component-gaku.burst-bridge')
    expect(within(screen.getByTestId('installed-plugins-list')).queryByText(/GakuBurstBridge/)).not.toBeInTheDocument()
    expect(within(compRow).getByTestId('installed-component-badge-gaku.burst-bridge')).toHaveTextContent('伴生组件')
    expect(compRow).toHaveTextContent('v0.2.0 (r0)')
    expect(within(compRow).getByTestId('installed-update-badge-gaku.burst-bridge')).toHaveTextContent(
      '有可用更新: v0.2.0 (r1)',
    )
    expect(within(compRow).queryByRole('switch')).not.toBeInTheDocument()
    expect(within(compRow).queryByRole('checkbox')).not.toBeInTheDocument()
    expect(within(compRow).getByTestId('uninstall-btn-gaku.burst-bridge')).toBeInTheDocument()

    // Component update opens confirmation dialog with release notes and triggers install on confirm
    fireEvent.click(within(compRow).getByTestId('installed-update-btn-gaku.burst-bridge'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-update-dialog')).toBeInTheDocument()
    })
    expect(screen.getByTestId('confirm-update-versions')).toHaveTextContent('v0.2.0 (r0) → v0.2.0 (r1)')
    expect(screen.getByTestId('confirm-update-release-notes')).toHaveTextContent('GakuBurstBridge.dll')
    fireEvent.click(screen.getByTestId('confirm-update-btn'))
    await waitFor(() => {
      expect(requestSpy).toHaveBeenCalledWith('package.install', {
        packageId: 'gaku.burst-bridge',
        repoFullName: 'crested-ezios/GakuBurstBridge',
        channel: 'stable',
        version: undefined,
      })
    })
  })

  it('shows clear cross-fork replacement, unmanaged overwrite confirmation, and reverse-dependency uninstall error', async () => {
    const seed = await mockBridge.request('state.get', {})
    const motionEntry = seed.catalog.find((c) => c.id === 'gaku.motion')!
    const bridgeEntry = seed.catalog.find((c) => c.id === 'gaku.burst-bridge')!
    const depBridge = new MockMarketBridgeClient({
      catalog: [
        {
          ...motionEntry,
          dependencies: [{ id: 'gaku.burst-bridge', versionRange: '>=0.1.0', kind: 'required' }],
        },
        {
          ...motionEntry,
          entryKey: 'gaku.motion#54yq/gakumotion',
          repoFullName: '54yq/GakuMotion',
          maintainers: ['54yq'],
          repositoryUrl: 'https://github.com/54yq/GakuMotion',
          upstream: {
            repositoryUrl: 'https://github.com/Gaku-Mod-Tools/GakuMotion',
            relationship: 'fork',
            authors: ['crested-ezios'],
          },
          allSources: [],
          releases: [
            {
              ...motionEntry.releases[0],
              version: '1.0.0',
            },
          ],
        },
        bridgeEntry,
        {
          id: 'manual.plugin',
          entryKey: 'manual.plugin#dev/manual-plugin',
          repoFullName: 'dev/manual-plugin',
          defaultBranch: 'main',
          kind: 'plugin',
          systemPlugin: false,
          name: 'Manual Plugin',
          localizedNames: { 'zh-CN': '手动安装插件' },
          summary: 'Manual overwrite test',
          localizedSummaries: {},
          authors: ['dev'],
          maintainers: ['dev'],
          license: 'MIT',
          categories: [],
          tags: [],
          repositoryUrl: 'https://github.com/dev/manual-plugin',
          issuesUrl: '',
          homepageUrl: '',
          minLoaderVersion: '>=1.1.0',
          entryDll: 'ManualPlugin.dll',
          auxiliaryDlls: [],
          dependencies: [],
          conflicts: [],
          primaryTier: 'curated',
          primaryFeedId: 'curated',
          primarySourceUrl: 'https://example.com/curated.json',
          distributionChannel: 'author',
          reviewStatus: 'reviewed',
          hasRelease: true,
          unreviewed: false,
          withdrawn: { withdrawn: false, reason: '', replacementId: '', severity: 'high' },
          allSources: [],
          releases: [
            {
              version: '1.0.0',
              prerelease: false,
              publishedAtUtc: '2026-12-01T00:00:00Z',
              downloadUrl: 'https://example.com/manual.zip',
              assetName: 'ManualPlugin.zip',
              sha256: 'aaaa',
              releaseNotes: '',
              sizeBytes: 1000,
            },
          ],
        },
      ],
      localPlugins: [
        ...seed.localPlugins,
        {
          dllFilename: 'ManualPlugin.dll',
          pluginId: 'manual.plugin',
          name: 'Manual Plugin',
          version: '0.5.0',
          subVersion: '',
          loadState: 6,
          configuredEnabled: true,
          isSystemPlugin: false,
          isAuxiliary: false,
          hasWebPanel: false,
          hasImGuiPanel: false,
          statusReason: '',
        },
      ],
    })
    setMarketBridge(depBridge)

    render(<App />)
    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion#54yq/gakumotion')).toBeInTheDocument()
    })

    // 1. Cross-fork replacement feedback names conflicting source, target repo, and UserData preservation
    fireEvent.click(screen.getByTestId('install-btn-gaku.motion#54yq/gakumotion'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-replace-alert')).toBeInTheDocument()
    })
    const replaceAlert = screen.getByTestId('confirm-replace-alert')
    expect(replaceAlert).toHaveTextContent('Gaku-Mod-Tools/GakuMotion')
    expect(replaceAlert).toHaveTextContent('54yq/GakuMotion')
    expect(replaceAlert).toHaveTextContent('UserData/')
    expect(replaceAlert).toHaveTextContent('无法撤销')
    fireEvent.click(screen.getByTestId('close-detail-btn'))

    // 2. Unmanaged local file overwrite confirmation
    fireEvent.click(screen.getByTestId('install-btn-manual.plugin'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-overwrite-alert')).toBeInTheDocument()
    })
    const overwriteAlert = screen.getByTestId('confirm-overwrite-alert')
    expect(overwriteAlert).toHaveTextContent('manual.plugin')
    expect(overwriteAlert).toHaveTextContent('未托管')
    expect(overwriteAlert).toHaveTextContent('UserData/')
    fireEvent.click(screen.getByTestId('close-detail-btn'))

    // 3. Reverse-dependency uninstall block shows clear cause & actionable instruction (not file-lock message)
    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('uninstall-btn-gaku.burst-bridge')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('uninstall-btn-gaku.burst-bridge'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-uninstall-btn')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('confirm-uninstall-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('action-notice')).toBeInTheDocument()
    })
    const notice = screen.getByTestId('action-notice')
    expect(notice).toHaveTextContent('gaku.burst-bridge')
    expect(notice).toHaveTextContent('gaku.motion')
    expect(notice).toHaveTextContent('先卸载依赖此项的插件或组件')
    expect(notice).not.toHaveTextContent('未被占用')
  })

  it('renders GFM Markdown safely, intercepts external links, and filters unsafe protocols', () => {
    const openSpy = vi.spyOn(marketStore, 'openExternalUrl').mockResolvedValue()
    const md = [
      '# Title One',
      '',
      '## Subtitle Two',
      '',
      '- item A',
      '- [x] done task',
      '',
      '| ColA | ColB |',
      '| --- | --- |',
      '| val1 | val2 |',
      '',
      '```ts',
      'const x = 42',
      '```',
      '',
      '[Safe Link](https://github.com/Gaku-Mod-Tools/GakuLoader)',
      '[Bad JS](javascript:alert(1))',
      '![SafeImg](https://example.com/ok.png)',
      '![UnsafeImg](http://example.com/bad.png)',
      '<script>window.__xss = true</script>',
    ].join('\n')

    const { container } = render(<MarkdownView content={md} testId="md-test" />)
    const root = screen.getByTestId('md-test')

    expect(root.querySelector('h1')).toHaveTextContent('Title One')
    expect(root.querySelector('h2')).toHaveTextContent('Subtitle Two')
    expect(root.querySelectorAll('li').length).toBeGreaterThanOrEqual(2)
    const checkbox = root.querySelector('input[type="checkbox"]') as HTMLInputElement | null
    expect(checkbox).not.toBeNull()
    expect(checkbox?.disabled).toBe(true)
    expect(checkbox?.checked).toBe(true)

    expect(root.querySelector('table')).toBeInTheDocument()
    expect(root.querySelector('th')).toHaveTextContent('ColA')
    const cells = root.querySelectorAll('td')
    expect(cells[0]).toHaveTextContent('val1')
    expect(cells[1]).toHaveTextContent('val2')
    expect(root.querySelector('pre code')).toHaveTextContent('const x = 42')
    expect(container.querySelector('script')).toBeNull()

    const safeLink = screen.getByRole('link', { name: 'Safe Link' })
    expect(safeLink).toHaveAttribute('title', 'https://github.com/Gaku-Mod-Tools/GakuLoader')
    const clickEvt = new MouseEvent('click', { bubbles: true, cancelable: true })
    safeLink.dispatchEvent(clickEvt)
    expect(clickEvt.defaultPrevented).toBe(true)
    expect(openSpy).toHaveBeenCalledWith('https://github.com/Gaku-Mod-Tools/GakuLoader')

    // javascript: link rendered as plain span, not anchor
    const jsText = screen.getByText('Bad JS')
    expect(jsText.tagName.toLowerCase()).toBe('span')
    expect(jsText.closest('a')).toBeNull()

    // https:// image renders as <img>, http:// image falls back to alt text span
    const imgs = root.querySelectorAll('img')
    expect(imgs).toHaveLength(1)
    expect(imgs[0]).toHaveAttribute('src', 'https://example.com/ok.png')
    expect(screen.getByText('UnsafeImg')).toBeInTheDocument()

    openSpy.mockRestore()
  })

  it('switches DetailModal Release Notes tab by version and renders Markdown in install plan', async () => {
    const user = userEvent.setup()
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('detail-btn-gaku.motion')).toBeInTheDocument()
    })

    // 1. Open GakuMotion detail -> README renders as Markdown
    fireEvent.click(screen.getByTestId('detail-btn-gaku.motion'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-docs-content')).toBeInTheDocument()
    })
    const docsEl = screen.getByTestId('detail-docs-content')
    expect(docsEl.querySelector('h1')).toHaveTextContent('GakuMotion')
    expect(docsEl.querySelector('table')).toBeInTheDocument()
    expect(docsEl.querySelector('pre code')).toHaveTextContent('gaku_status')

    // 2. Release Notes tab shows 0.8.0 notes and switches dynamically when channel changes to prerelease
    fireEvent.click(screen.getByTestId('detail-tab-release-notes'))
    await waitFor(() => {
      expect(screen.getByTestId('release-notes-meta')).toHaveTextContent('v0.8.0')
      expect(screen.getByTestId('detail-docs-content')).toHaveTextContent('v0.8.0 变更内容')
    })

    await user.click(screen.getByTestId('detail-channel-select'))
    await waitFor(() => {
      expect(screen.getByRole('option', { name: '预发布版' })).toBeInTheDocument()
    })
    await user.click(screen.getByRole('option', { name: '预发布版' }))
    await waitFor(() => {
      expect(screen.getByTestId('release-notes-meta')).toHaveTextContent('v0.9.0-beta.1')
      expect(screen.getByTestId('detail-docs-content')).toHaveTextContent('v0.9.0-beta.1 预发布')
    })

    fireEvent.click(screen.getByTestId('close-detail-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('detail-modal')).not.toBeInTheDocument()
    })

    // 3. Entry with empty releaseNotes shows concise empty notice
    fireEvent.click(screen.getByTestId('detail-btn-legacy.unsafe-cam'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-tab-release-notes')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('detail-tab-release-notes'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-no-release-notes')).toHaveTextContent('暂无发行说明')
    })
    fireEvent.click(screen.getByTestId('close-detail-btn'))

    // 4. Install plan panel renders target version Markdown release notes
    fireEvent.click(screen.getByTestId('detail-btn-gakuloader.core'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-install-btn')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('detail-install-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('install-plan-panel')).toBeInTheDocument()
      expect(screen.getByTestId('install-plan-release-notes')).toBeInTheDocument()
    })
    const planNotes = screen.getByTestId('install-plan-release-notes')
    expect(planNotes.querySelector('h3')).toHaveTextContent('Loader v1.3.0')
    expect(planNotes.querySelector('a')).toHaveAttribute(
      'href',
      'https://github.com/Gaku-Mod-Tools/GakuLoader/releases/tag/v1.3.0',
    )
  })

  it('requires confirmation with release notes before updating plugins or Loader in InstalledView', async () => {
    const requestSpy = vi.spyOn(mockBridge, 'request')
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('tab-installed')).toBeInTheDocument()
    })
    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('installed-update-btn-gaku.motion')).toBeInTheDocument()
    })

    // 1. Plugin row update dialog: cancel does NOT call package.install
    fireEvent.click(screen.getByTestId('installed-update-btn-gaku.motion'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-update-dialog')).toBeInTheDocument()
    })
    expect(screen.getByTestId('confirm-update-versions')).toHaveTextContent('v0.7.0 → v0.8.0')
    expect(screen.getByTestId('confirm-update-release-notes')).toHaveTextContent('v0.8.0 变更内容')
    fireEvent.click(screen.getByTestId('cancel-update-btn'))
    await waitFor(() => {
      expect(screen.queryByTestId('confirm-update-dialog')).not.toBeInTheDocument()
    })
    expect(requestSpy).not.toHaveBeenCalledWith('package.install', expect.anything())

    // 2. Loader update dialog: confirm triggers package.install for gakuloader.core
    fireEvent.click(screen.getByTestId('stage-loader-update-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('confirm-update-dialog')).toBeInTheDocument()
    })
    expect(screen.getByTestId('confirm-update-versions')).toHaveTextContent('v1.2.0 → v1.3.0')
    expect(screen.getByTestId('confirm-update-release-notes')).toHaveTextContent('Ed25519')
    fireEvent.click(screen.getByTestId('confirm-update-btn'))
    await waitFor(() => {
      expect(requestSpy).toHaveBeenCalledWith('package.install', expect.objectContaining({
        packageId: 'gakuloader.core', repoFullName: 'Gaku-Mod-Tools/GakuLoader', channel: 'stable',
      }))
    })
  })

  it('labels supplemental github-discovered entries clearly without false conflict verdicts', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-moddir.camera-preset')).toBeInTheDocument()
    })

    expect(screen.getByTestId('unreviewed-badge-moddir.camera-preset')).toHaveTextContent('未审核')
    expect(screen.getByTestId('unreviewed-badge-moddir.camera-preset')).toHaveAttribute(
      'title',
      '当前插件未经过社区测试，不提供兼容性保障',
    )
    expect(screen.getByTestId('unconfirmed-badge-moddir.camera-preset')).toHaveTextContent('未确认')
    expect(screen.queryByTestId('compat-badge-moddir.camera-preset')).not.toBeInTheDocument()

    // Direct unit check on resolveEntryCompatibility for supplemental entry with no compatibility declaration
    const snap = await mockBridge.request('state.get', {})
    const bareEntry = {
      ...snap.catalog.find((c) => c.id === 'moddir.camera-preset')!,
      compatibility: undefined,
      minLoaderVersion: '',
      conflicts: [],
    }
    const verdictZh = resolveEntryCompatibility(bareEntry, snap, 'zh-CN')
    expect(verdictZh.status).toBe('unknown')
    expect(verdictZh.source).toBe('supplemental')
    expect(verdictZh.tooltip).toContain('未声明兼容范围（不保证兼容）')

    const verdictEn = resolveEntryCompatibility(bareEntry, snap, 'en')
    expect(verdictEn.status).toBe('unknown')
    expect(verdictEn.tooltip).toContain('Compatibility range not declared')
  })

  it('distinguishes unmanaged known/unknown/cross-origin plugins and PE components without bypassing confirmReplace', async () => {
    const requestSpy = vi.spyOn(mockBridge, 'request')
    const baseSnap = await mockBridge.request('state.get', {})
    const bbCatalog = {
      ...baseSnap.catalog.find((c) => c.id === 'gaku.burst-bridge')!,
      entryDll: 'GakuBurstBridge.dll',
      allSources: [],
      releases: [
        {
          version: '0.2.1',
          revision: null,
          releaseTag: 'v0.2.1',
          prerelease: false,
          publishedAtUtc: '2026-12-04T09:00:00Z',
          downloadUrl: 'https://github.com/crested-ezios/GakuBurstBridge/releases/download/v0.2.1/bb.zip',
          assetName: 'GakuBurstBridge-0.2.1-win-x64.zip',
          sha256: '',
          releaseNotes: '## v0.2.1',
          sizeBytes: 1024,
        },
      ],
    }
    const vrCatalog = {
      ...baseSnap.catalog.find((c) => c.id === 'gaku.motion')!,
      id: 'gaku.vrify',
      entryKey: 'gaku.vrify#crested-ezios/gakumas-vrify',
      repoFullName: 'crested-ezios/gakumas-VRify',
      repositoryUrl: 'https://github.com/crested-ezios/gakumas-VRify',
      name: 'GakuVRify',
      entryDll: 'GakuVRify.dll',
      maintainers: ['crested-ezios'],
      allSources: [],
      releases: [
        {
          version: '1.2.1+gaku.1',
          revision: 1,
          releaseTag: 'v1.2.1+gaku.1',
          prerelease: false,
          publishedAtUtc: '2026-12-04T09:00:00Z',
          downloadUrl: 'https://github.com/crested-ezios/gakumas-VRify/releases/download/v1.2.1%2Bgaku.1/vr.zip',
          assetName: 'GakuVRify-1.2.1+gaku.1-win-x64.zip',
          sha256: '',
          releaseNotes: '### VRify r1',
          sizeBytes: 2048,
        },
      ],
    }
    const disabledEntry = {
      ...vrCatalog,
      id: 'gkms.re.host',
      entryKey: 'gkms.re.host#crested-ezios/gakulocalifyrehost',
      repoFullName: 'crested-ezios/GakuLocalifyReHost',
      repositoryUrl: 'https://github.com/crested-ezios/GakuLocalifyReHost',
      name: 'GakuLocalify RE Host',
      entryDll: 'GakuLocalifyReHost.dll',
    }

    mockBridge = new MockMarketBridgeClient({
      catalog: [...baseSnap.catalog.filter((c) => c.id !== 'gaku.burst-bridge'), bbCatalog, vrCatalog, disabledEntry],
      receipts: {},
      localPlugins: [
        {
          dllFilename: 'GakuVRify.dll',
          pluginId: 'gaku.vrify',
          name: 'GakuVRify',
          version: '1.2.1',
          revision: null,
          subVersion: '',
          loadState: 2,
          configuredEnabled: true,
          isSystemPlugin: false,
          isAuxiliary: false,
          hasWebPanel: false,
          hasImGuiPanel: true,
          statusReason: '',
          runtimeRepositoryUrl: 'https://github.com/crested-ezios/gakumas-VRify',
          versionSource: 'plugin-abi',
        },
        {
          dllFilename: 'GakuBurstBridge.dll',
          pluginId: '',
          name: '',
          version: '0.2.0',
          peFileVersion: '0.2.0',
          versionSource: 'pe-resource',
          revision: null,
          subVersion: '',
          loadState: 0,
          configuredEnabled: false,
          isSystemPlugin: false,
          isAuxiliary: true,
          hasWebPanel: false,
          hasImGuiPanel: false,
          statusReason: '',
        },
        {
          dllFilename: 'gakulocalifyREhost.dll',
          pluginId: '',
          name: '',
          version: '',
          versionSource: 'unknown',
          subVersion: '',
          loadState: 0,
          configuredEnabled: false,
          isSystemPlugin: false,
          isAuxiliary: false,
          hasWebPanel: false,
          hasImGuiPanel: false,
          statusReason: '',
        },
      ],
    })
    setMarketBridge(mockBridge)
    const spy = vi.spyOn(mockBridge, 'request')

    render(<App />)
    await waitFor(() => {
      expect(screen.getByTestId('tab-installed')).toBeInTheDocument()
    })
    expect(screen.getByTestId('local-installed-gkms.re.host')).toBeInTheDocument()
    expect(screen.getByTestId('install-btn-gkms.re.host')).toHaveTextContent(/^接管$/)
    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('installed-unmanaged-badge-gaku.vrify')).toHaveTextContent('未接管 · 来源已知')
      expect(screen.getByTestId('installed-unmanaged-badge-GakuBurstBridge.dll')).toHaveTextContent('未接管 · 来源未知')
    })

    // A known newer package gets an update label. An unknown local revision only offers takeover.
    expect(screen.getByTestId('installed-takeover-btn-GakuBurstBridge.dll')).toHaveTextContent('接管并更新')
    expect(screen.getByTestId('installed-takeover-btn-gaku.vrify')).toHaveTextContent(/^接管$/)
    expect(screen.queryByTestId('installed-update-badge-gaku.vrify')).not.toBeInTheDocument()
    expect(screen.getByTestId('installed-takeover-btn-gakulocalifyREhost.dll')).toHaveTextContent(/^接管$/)
    expect(screen.getByTestId('installed-component-GakuBurstBridge.dll')).toHaveTextContent('PE 版本')
    fireEvent.click(screen.getByTestId('installed-takeover-btn-gaku.vrify'))
    await waitFor(() => {
      expect(screen.getByTestId('detail-modal')).toBeInTheDocument()
      expect(screen.getByTestId('confirm-overwrite-alert')).toBeInTheDocument()
    })
    expect(spy).toHaveBeenCalledWith(
      'package.planInstall',
      expect.objectContaining({ packageId: 'gaku.vrify', repoFullName: 'crested-ezios/gakumas-VRify' }),
    )
    expect(spy).not.toHaveBeenCalledWith('package.install', expect.objectContaining({ confirmReplace: true }))
    requestSpy.mockRestore()
    spy.mockRestore()
  })
})
