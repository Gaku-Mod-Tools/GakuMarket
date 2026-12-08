import { fireEvent, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { expect, it, vi } from 'vitest'
import App from '@/App'
import { MockMarketBridgeClient, setMarketBridge } from '@/bridge'
import { getRepositoryReleasesUrl } from '@/lib/catalogUtils'

it('opens the public release page for an unconfirmed entry whose release cannot be managed', async () => {
  const seed = new MockMarketBridgeClient()
  const snapshot = await seed.request('state.get', {})
  const entry = {
    ...snapshot.catalog.find((candidate) => candidate.id === 'moddir.camera-preset')!,
    hasPublishedRelease: true,
    hasRelease: false,
    releases: [],
    allSources: [],
  }
  const bridge = new MockMarketBridgeClient({ catalog: [entry] })
  const request = vi.spyOn(bridge, 'request')
  setMarketBridge(bridge)
  render(<App />)

  const card = await screen.findByTestId(`catalog-card-${entry.id}`)
  const button = within(card).getByRole('button', { name: '前往下载' })
  expect(button).toBeEnabled()
  fireEvent.click(button)
  expect(request).toHaveBeenCalledWith('link.open', { url: `${entry.repositoryUrl}/releases` })
  expect(request.mock.calls.some(([method]) => method === 'package.planInstall')).toBe(false)

  fireEvent.click(within(card).getByRole('button', { name: '详情' }))
  const detail = await screen.findByTestId('detail-modal')
  expect(within(detail).queryByTestId('detail-channel-select')).not.toBeInTheDocument()
  fireEvent.click(within(detail).getByRole('button', { name: '前往下载' }))
  expect(request.mock.calls.filter(([method]) => method === 'link.open')).toHaveLength(2)
})

it('disables the external download and explains why when the repository has no published release', async () => {
  const seed = new MockMarketBridgeClient()
  const snapshot = await seed.request('state.get', {})
  const entry = {
    ...snapshot.catalog.find((candidate) => candidate.id === 'moddir.camera-preset')!,
    hasPublishedRelease: false,
    hasRelease: false,
    releases: [],
    allSources: [],
  }
  const bridge = new MockMarketBridgeClient({ catalog: [entry] })
  const request = vi.spyOn(bridge, 'request')
  setMarketBridge(bridge)
  render(<App />)

  const hint = await screen.findByTestId(`external-download-btn-${entry.id}-hint`)
  const button = within(hint).getByRole('button', { name: '前往下载' })
  expect(button).toBeDisabled()
  await userEvent.hover(hint)
  expect(await screen.findByRole('tooltip')).toHaveTextContent('暂无发行版本')
  fireEvent.click(button)
  expect(request.mock.calls.some(([method]) => method === 'link.open')).toBe(false)
})

it('normalizes recognized repository URLs without following a feed-supplied redirect or asset URL', () => {
  expect(getRepositoryReleasesUrl('https://github.com/Owner/Repo.git?tab=readme')).toBe('https://github.com/Owner/Repo/releases')
  expect(getRepositoryReleasesUrl('https://gitee.com/Owner/Repo/')).toBe('https://gitee.com/Owner/Repo/releases')
  expect(getRepositoryReleasesUrl('https://github.com/Owner/Repo/releases/download/a/file.zip')).toBe('')
  expect(getRepositoryReleasesUrl('https://github.com.example.org/Owner/Repo')).toBe('')
})
