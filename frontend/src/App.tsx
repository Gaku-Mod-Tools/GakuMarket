import * as React from 'react'
import {
  RiCheckFill,
  RiCompass3Fill,
  RiErrorWarningFill,
  RiFlaskFill,
  RiLoader4Fill,
  RiPlugFill,
  RiRefreshFill,
  RiRestartLine,
  RiSettings3Fill,
  RiUploadCloud2Fill,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Button } from '@/components/ui/button'
import { TooltipProvider } from '@/components/ui/tooltip'
import { DetailModal } from '@/components/DetailModal'
import { DiscoverView } from '@/components/DiscoverView'
import { InstalledView } from '@/components/InstalledView'
import { SettingsView } from '@/components/SettingsView'
import { cn } from '@/lib/utils'
import { useMarketAppearanceEffect, useMarketTextInputBridge } from './hooks'
import { resolveFallbackLanguage, t, tf } from './i18n'
import { marketStore, useMarketStore } from './store'

type TabId = 'discover' | 'installed' | 'settings'

export default function App() {
  const ready = useMarketStore((s) => s.ready)
  const connected = useMarketStore((s) => s.connected)
  const bridgeKind = useMarketStore((s) => s.bridgeKind)
  const error = useMarketStore((s) => s.error)
  const notice = useMarketStore((s) => s.notice)
  const snapshot = useMarketStore((s) => s.snapshot)
  const selectedDetail = useMarketStore((s) => s.selectedDetail)
  const detailLoading = useMarketStore((s) => s.detailLoading)
  const detailError = useMarketStore((s) => s.detailError)
  const activePlan = useMarketStore((s) => s.activePlan)
  const appearance = useMarketStore((s) => s.appearance)
  const supportedMethods = useMarketStore((s) => s.supportedMethods)

  const [activeTab, setActiveTab] = React.useState<TabId>('discover')

  React.useEffect(() => {
    void marketStore.start()
  }, [])

  useMarketAppearanceEffect(appearance)
  useMarketTextInputBridge(supportedMethods.includes('shell.setTextInputActive'))

  if (!ready || !connected || !snapshot) {
    const fallbackLang = resolveFallbackLanguage()
    return (
      <div className="flex h-full min-h-full w-full flex-col items-center justify-center gap-4 bg-background p-6 text-muted-foreground">
        {error ? (
          <div className="flex max-w-md flex-col items-center gap-3 rounded-md border bg-card p-5 text-center">
            <RiPlugFill className="size-6 text-destructive" />
            <p className="text-gaku-md font-medium text-foreground">{t(fallbackLang, 'bridgeUnavailableTitle')}</p>
            <p className="text-gaku-xs">{error}</p>
            <Button type="button" variant="outline" size="sm" onClick={() => void marketStore.start()}>
              <RiRefreshFill className="size-4" />
              {t(fallbackLang, 'reconnectBtn')}
            </Button>
          </div>
        ) : (
          <div className="flex flex-col items-center gap-2.5">
            <RiLoader4Fill className="size-7 animate-spin text-primary" />
            <p className="text-gaku-base">{t(fallbackLang, 'connectingLabel')}</p>
          </div>
        )}
      </div>
    )
  }

  const lang = snapshot.settings.language
  const pendingCount = snapshot.stagedOperations.length
  const needsUpdater = snapshot.stagedOperations.some((op) => op.requiresCoreUpdater || op.kind === 'loader')
  const missingUpdater = needsUpdater && !snapshot.host.updaterPresent
  const applyOnExit = snapshot.host.updaterPresent && (needsUpdater || snapshot.host.updaterArmedOnExit)
  const pendingInstructions = missingUpdater
    ? 'pendingChangesUpdaterMissing'
    : applyOnExit
      ? 'pendingChangesAfterExit'
      : 'pendingChangesAfterRestart'

  return (
    <TooltipProvider delayDuration={150}>
      <div className="flex h-full min-h-full w-full flex-col overflow-hidden bg-background text-foreground">
      {bridgeKind === 'mock' && (
        <Alert variant="warning" className="rounded-none border-x-0 border-t-0 py-1.5" data-testid="mock-banner">
          <RiFlaskFill className="size-4" />
          <AlertDescription className="text-gaku-xs">
            {t(lang, 'previewModeBanner')}
          </AlertDescription>
        </Alert>
      )}

      {/* Header & Tabs */}
      <header className="flex w-full shrink-0 flex-wrap items-center justify-between gap-3 border-b bg-card px-5 py-3">
        <h1 className="text-gaku-title font-semibold leading-tight tracking-tight">{t(lang, 'appTitle')}</h1>

        <nav className="flex flex-wrap items-center gap-1.5" role="tablist">
          <Button
            type="button"
            size="sm"
            variant={activeTab === 'discover' ? 'default' : 'ghost'}
            onClick={() => setActiveTab('discover')}
            data-testid="tab-discover"
          >
            <RiCompass3Fill className="size-4" />
            {t(lang, 'tabDiscover')}
          </Button>
          <Button
            type="button"
            size="sm"
            variant={activeTab === 'installed' ? 'default' : 'ghost'}
            onClick={() => setActiveTab('installed')}
            data-testid="tab-installed"
          >
            <RiUploadCloud2Fill className="size-4" />
            {t(lang, 'tabInstalled')}
            {pendingCount > 0 && (
              <span
                className={cn(
                  'ml-0.5 inline-flex h-4 min-w-4 items-center justify-center rounded-full px-1 font-mono text-gaku-micro font-semibold',
                  activeTab === 'installed'
                    ? 'bg-primary-foreground/20 text-primary-foreground'
                    : 'border border-warning/50 bg-warning/20 text-foreground',
                )}
                data-testid="tab-installed-pending-badge"
              >
                {pendingCount}
              </span>
            )}
          </Button>
          <Button
            type="button"
            size="sm"
            variant={activeTab === 'settings' ? 'default' : 'ghost'}
            onClick={() => setActiveTab('settings')}
            data-testid="tab-settings"
          >
            <RiSettings3Fill className="size-4" />
            {t(lang, 'tabSettings')}
          </Button>
        </nav>
      </header>

      {pendingCount > 0 && (
        <Alert
          role="status"
          variant={missingUpdater ? 'warning' : 'info'}
          className="shrink-0 rounded-none border-x-0 border-t-0 px-5 py-2"
          data-testid="restart-pending-notice"
        >
          {missingUpdater ? (
            <RiErrorWarningFill aria-hidden="true" className="mt-0.5 size-4 shrink-0" />
          ) : (
            <RiRestartLine aria-hidden="true" className="mt-0.5 size-4 shrink-0 text-primary" />
          )}
          <AlertDescription className="flex flex-wrap items-baseline gap-x-2 text-gaku-xs">
            <span className="font-semibold">{tf(lang, 'pendingChangesCount', { count: pendingCount })}</span>
            <span>{t(lang, pendingInstructions)}</span>
          </AlertDescription>
        </Alert>
      )}

      {/* Main Content */}
      <main className="min-h-0 flex-1 overflow-y-auto px-5 py-4">
        <div className="space-y-4">
          {notice && (
            <Alert variant={notice.kind === 'error' ? 'destructive' : 'info'} data-testid="action-notice">
              {notice.kind === 'error' ? <RiErrorWarningFill className="size-4" /> : <RiCheckFill className="size-4" />}
              <AlertDescription className="flex items-center justify-between gap-2 text-gaku-sm">
                <span>{notice.text}</span>
                <button
                  type="button"
                  className="text-gaku-xs underline"
                  onClick={() => marketStore.clearNotice()}
                >
                  {t(lang, 'closeBtn')}
                </button>
              </AlertDescription>
            </Alert>
          )}

          {activeTab === 'discover' && <DiscoverView snapshot={snapshot} />}
          {activeTab === 'installed' && <InstalledView snapshot={snapshot} />}
          {activeTab === 'settings' && <SettingsView snapshot={snapshot} />}
        </div>
      </main>

      {selectedDetail && (
        <DetailModal
          entry={selectedDetail}
          snapshot={snapshot}
          plan={activePlan}
          loading={detailLoading}
          loadError={detailError}
        />
      )}
      </div>
    </TooltipProvider>
  )
}
