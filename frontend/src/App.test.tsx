import { act, fireEvent, render, screen, waitFor } from '@testing-library/react'
import { beforeEach, describe, expect, it } from 'vitest'
import App from './App'
import { MockMarketBridgeClient, setMarketBridge } from './bridge'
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

  it('renders discover catalog with trust badges, withdrawn alert, and disabled no-release button', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion')).toBeInTheDocument()
    })

    expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('插件市场')
    expect(screen.queryByText(/Loader v/)).not.toBeInTheDocument()
    expect(screen.getByTestId('tab-discover')).toHaveClass('text-primary-foreground', 'text-gaku-xs')
    expect(screen.getByTestId('install-btn-gaku.motion')).toHaveClass('text-primary-foreground', 'text-gaku-xs')

    expect(screen.getByTestId('unreviewed-warning-banner')).toBeInTheDocument()
    expect(screen.getByTestId('withdrawn-alert-legacy.unsafe-cam')).toBeInTheDocument()
    expect(screen.getByTestId('install-btn-legacy.unsafe-cam')).toBeDisabled()
    expect(screen.getByTestId('no-release-community.wip-pose')).toBeInTheDocument()
    expect(screen.getByTestId('install-btn-community.wip-pose')).toBeDisabled()

    // Opt-out of unreviewed GitHub discovered repos
    fireEvent.click(screen.getByTestId('toggle-hide-unreviewed'))
    await waitFor(() => {
      expect(screen.queryByTestId('catalog-card-community.wip-pose')).not.toBeInTheDocument()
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

  it('supports installed tab, Magpie auto-stage, loader self-update, and plugin enable toggle', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('tab-installed')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('tab-installed'))
    await waitFor(() => {
      expect(screen.getByTestId('loader-core-card')).toBeInTheDocument()
      expect(screen.getByTestId('magpie-autostage-card')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('stage-all-official-btn'))
    await waitFor(() => {
      expect(screen.getByTestId('restart-apply-now-btn')).not.toBeDisabled()
    })

    const toggle = screen.getByTestId('enable-toggle-GakuMotion.dll') as HTMLInputElement
    expect(toggle.checked).toBe(true)
    fireEvent.click(toggle)
    await waitFor(() => {
      expect((screen.getByTestId('enable-toggle-GakuMotion.dll') as HTMLInputElement).checked).toBe(false)
    })
  })

  it('supports settings tab without language selector, feeds CRUD, and host-driven i18n sync', async () => {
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
    })

    // Host switches language to English
    act(() => {
      mockBridge.simulateHostLanguageChange('en')
    })
    await waitFor(() => {
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('Plugin Marketplace')
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('Discover')
    })

    // Host switches language to Japanese
    act(() => {
      mockBridge.simulateHostLanguageChange('ja')
    })
    await waitFor(() => {
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('プラグインマーケット')
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('プラグイン検索')
    })
  })
})
