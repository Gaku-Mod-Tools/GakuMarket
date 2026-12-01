import { fireEvent, render, screen, waitFor } from '@testing-library/react'
import { beforeEach, describe, expect, it } from 'vitest'
import App from './App'
import { MockMarketBridgeClient, setMarketBridge } from './bridge'

describe('GakuMarket UI', () => {
  beforeEach(() => {
    setMarketBridge(new MockMarketBridgeClient())
  })

  it('renders discover catalog with trust badges, withdrawn alert, and disabled no-release button', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('catalog-card-gaku.motion')).toBeInTheDocument()
    })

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
      expect(screen.getByTestId('header-pending-badge')).toBeInTheDocument()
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

  it('supports settings tab with China mirror PAT non-leak note, feeds CRUD, and i18n switch', async () => {
    render(<App />)

    await waitFor(() => {
      expect(screen.getByTestId('tab-settings')).toBeInTheDocument()
    })

    fireEvent.click(screen.getByTestId('tab-settings'))
    await waitFor(() => {
      expect(screen.getByTestId('pat-security-note')).toBeInTheDocument()
      expect(screen.getByTestId('custom-feeds-card')).toBeInTheDocument()
    })

    fireEvent.change(screen.getByTestId('new-feed-id'), { target: { value: 'custom.test' } })
    fireEvent.change(screen.getByTestId('new-feed-name'), { target: { value: 'Custom Test' } })
    fireEvent.change(screen.getByTestId('new-feed-url'), { target: { value: 'https://example.com/custom.json' } })
    fireEvent.click(screen.getByTestId('add-feed-btn'))

    await waitFor(() => {
      expect(screen.getByTestId('remove-feed-custom.test')).toBeInTheDocument()
    })

    // Switch language to English
    fireEvent.change(screen.getByTestId('language-select'), { target: { value: 'en' } })
    await waitFor(() => {
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('Discover')
    })

    // Switch language to Japanese
    fireEvent.change(screen.getByTestId('language-select'), { target: { value: 'ja' } })
    await waitFor(() => {
      expect(screen.getByTestId('tab-discover')).toHaveTextContent('プラグイン検索')
    })
  })
})
