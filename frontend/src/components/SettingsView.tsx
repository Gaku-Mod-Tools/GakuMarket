import * as React from 'react'
import { RiAddLine, RiDeleteBinLine, RiLockFill, RiSave3Fill } from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { ConfirmDialog } from '@/components/ui/confirm-dialog'
import { Input } from '@/components/ui/input'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { t, tf } from '@/i18n'
import type { CustomFeedSubscription, MarketSnapshot, ProxyMode } from '@/protocol'
import { marketStore } from '@/store'

export function SettingsView({ snapshot }: { snapshot: MarketSnapshot }) {
  const lang = snapshot.settings.language
  const [proxyMode, setProxyMode] = React.useState<ProxyMode>(snapshot.settings.proxyMode)
  const [proxyHost, setProxyHost] = React.useState(snapshot.settings.proxyHost)
  const [proxyPort, setProxyPort] = React.useState(String(snapshot.settings.proxyPort || 7890))
  const [chinaMirror, setChinaMirror] = React.useState(snapshot.settings.chinaMirrorEnabled)
  const [mirrorPrefix, setMirrorPrefix] = React.useState(snapshot.settings.mirrorPrefix)
  const [githubPat, setGithubPat] = React.useState('')

  const [newFeedId, setNewFeedId] = React.useState('')
  const [newFeedName, setNewFeedName] = React.useState('')
  const [newFeedUrl, setNewFeedUrl] = React.useState('')
  const [pendingRemoveFeed, setPendingRemoveFeed] = React.useState<CustomFeedSubscription | null>(null)

  const handleSaveNetwork = () => {
    const port = Number.parseInt(proxyPort, 10)
    void marketStore.updateSettings({
      proxyMode,
      proxyHost: proxyHost.trim(),
      proxyPort: Number.isFinite(port) && port > 0 && port <= 65535 ? port : 7890,
      chinaMirrorEnabled: chinaMirror,
      mirrorPrefix: mirrorPrefix.trim(),
      ...(githubPat.trim() ? { githubPat: githubPat.trim() } : {}),
    })
    setGithubPat('')
  }

  const handleAddFeed = () => {
    if (!newFeedId.trim() || !newFeedUrl.trim()) return
    void marketStore.addFeed(newFeedId.trim(), newFeedName.trim() || newFeedId.trim(), newFeedUrl.trim())
    setNewFeedId('')
    setNewFeedName('')
    setNewFeedUrl('')
  }

  const resultTypes = snapshot.settings.resultTypes ?? {
    reviewed: true,
    unreviewedPlugin: snapshot.settings.includeGithubDiscovered,
    potentialCompatible: snapshot.settings.includeGithubDiscovered,
    otherMod: false,
  }

  const updateResultType = (key: keyof typeof resultTypes, checked: boolean) => {
    const next = { ...resultTypes, [key]: checked }
    void marketStore.updateSettings({
      resultTypes: next,
      includeGithubDiscovered: next.unreviewedPlugin || next.potentialCompatible || next.otherMod,
    })
  }

  return (
    <div className="space-y-4">
      {/* Search Result Types */}
      <Card data-testid="result-types-card">
        <CardHeader className="pb-2">
          <CardTitle className="text-gaku-md">{t(lang, 'resultTypesTitle')}</CardTitle>
        </CardHeader>
        <CardContent>
          <div className="grid gap-2.5 sm:grid-cols-2">
            <label className="flex cursor-pointer items-center gap-2 text-gaku-sm">
              <input
                type="checkbox"
                checked={resultTypes.reviewed}
                onChange={(e) => updateResultType('reviewed', e.target.checked)}
                data-testid="result-type-reviewed"
              />
              <span>{t(lang, 'resultTypeReviewed')}</span>
            </label>
            <label className="flex cursor-pointer items-center gap-2 text-gaku-sm">
              <input
                type="checkbox"
                checked={resultTypes.unreviewedPlugin}
                onChange={(e) => updateResultType('unreviewedPlugin', e.target.checked)}
                data-testid="result-type-unreviewed-plugin"
              />
              <span>{t(lang, 'resultTypeUnreviewedPlugin')}</span>
            </label>
            <label className="flex cursor-pointer items-center gap-2 text-gaku-sm">
              <input
                type="checkbox"
                checked={resultTypes.potentialCompatible}
                onChange={(e) => updateResultType('potentialCompatible', e.target.checked)}
                data-testid="result-type-potential-compatible"
              />
              <span>{t(lang, 'resultTypePotentialCompatible')}</span>
            </label>
            <label className="flex cursor-pointer items-center gap-2 text-gaku-sm">
              <input
                type="checkbox"
                checked={resultTypes.otherMod}
                onChange={(e) => updateResultType('otherMod', e.target.checked)}
                data-testid="result-type-other-mod"
              />
              <span>{t(lang, 'resultTypeOtherMod')}</span>
            </label>
          </div>
        </CardContent>
      </Card>

      {/* Network Settings */}
      <Card>
        <CardHeader className="pb-2">
          <CardTitle className="text-gaku-md">{t(lang, 'networkTitle')}</CardTitle>
        </CardHeader>
        <CardContent className="space-y-3">
          <div className="space-y-1 text-gaku-xs">
            <span className="block text-muted-foreground">{t(lang, 'proxyModeLabel')}</span>
            <Select
              value={proxyMode}
              onValueChange={(v) => setProxyMode(v as ProxyMode)}
              items={{
                system: t(lang, 'proxySystem'),
                direct: t(lang, 'proxyDirect'),
                http: t(lang, 'proxyHttp'),
                socks5: t(lang, 'proxySocks5'),
              }}
            >
              <SelectTrigger className="w-full" data-testid="proxy-mode-select">
                <SelectValue />
              </SelectTrigger>
              <SelectContent>
                <SelectItem value="system">{t(lang, 'proxySystem')}</SelectItem>
                <SelectItem value="direct">{t(lang, 'proxyDirect')}</SelectItem>
                <SelectItem value="http">{t(lang, 'proxyHttp')}</SelectItem>
                <SelectItem value="socks5">{t(lang, 'proxySocks5')}</SelectItem>
              </SelectContent>
            </Select>
          </div>

          {(proxyMode === 'http' || proxyMode === 'socks5') && (
            <div className="grid gap-3 sm:grid-cols-3">
              <Input
                className="sm:col-span-2"
                aria-label={t(lang, 'proxyHostLabel')}
                placeholder="127.0.0.1"
                value={proxyHost}
                onChange={(e) => setProxyHost(e.target.value)}
                data-testid="proxy-host-input"
              />
              <Input
                type="number"
                aria-label={t(lang, 'proxyPortLabel')}
                placeholder="7890"
                value={proxyPort}
                onChange={(e) => setProxyPort(e.target.value)}
                data-testid="proxy-port-input"
              />
            </div>
          )}

          <div className="space-y-2 rounded-md border bg-muted/30 p-3">
            <label className="flex cursor-pointer items-center gap-2 text-gaku-sm font-medium">
              <input
                type="checkbox"
                checked={chinaMirror}
                onChange={(e) => setChinaMirror(e.target.checked)}
                data-testid="china-mirror-toggle"
              />
              <span>{t(lang, 'chinaMirrorLabel')}</span>
            </label>
            <Input
              aria-label={t(lang, 'mirrorPrefixAria')}
              placeholder="https://gh-proxy.com/"
              value={mirrorPrefix}
              onChange={(e) => setMirrorPrefix(e.target.value)}
              data-testid="mirror-prefix-input"
            />
            <Alert variant="info" className="py-2" data-testid="pat-security-note">
              <RiLockFill className="mt-0.5 size-4 shrink-0" />
              <AlertDescription className="text-gaku-xs">{t(lang, 'patSecurityNote')}</AlertDescription>
            </Alert>
          </div>

          <div className="flex flex-wrap items-end gap-2">
            <label className="min-w-[220px] flex-1 space-y-1 text-gaku-xs">
              <span className="block text-muted-foreground">{t(lang, 'githubPatLabel')}</span>
              <Input
                type="password"
                placeholder={snapshot.settings.hasGithubPat ? t(lang, 'patSavedHint') : 'ghp_...'}
                value={githubPat}
                onChange={(e) => setGithubPat(e.target.value)}
                data-testid="github-pat-input"
              />
            </label>
            {snapshot.settings.hasGithubPat && (
              <Button
                type="button"
                variant="outline"
                onClick={() => void marketStore.updateSettings({ clearGithubPat: true })}
              >
                {t(lang, 'clearPatBtn')}
              </Button>
            )}
            <Button type="button" onClick={handleSaveNetwork} data-testid="save-settings-btn">
              <RiSave3Fill className="size-4" />
              {t(lang, 'saveSettingsBtn')}
            </Button>
          </div>
        </CardContent>
      </Card>

      {/* Custom HTTPS Feeds CRUD */}
      <Card data-testid="custom-feeds-card">
        <CardHeader className="pb-2">
          <CardTitle className="text-gaku-md">{t(lang, 'customFeedsTitle')}</CardTitle>
        </CardHeader>
        <CardContent className="space-y-3">
          <div className="grid gap-2 sm:grid-cols-4">
            <Input
              aria-label={t(lang, 'feedIdPlaceholder')}
              placeholder={t(lang, 'feedIdPlaceholder')}
              value={newFeedId}
              onChange={(e) => setNewFeedId(e.target.value)}
              data-testid="new-feed-id"
            />
            <Input
              aria-label={t(lang, 'feedNamePlaceholder')}
              placeholder={t(lang, 'feedNamePlaceholder')}
              value={newFeedName}
              onChange={(e) => setNewFeedName(e.target.value)}
              data-testid="new-feed-name"
            />
            <Input
              className="sm:col-span-2"
              aria-label={t(lang, 'feedUrlPlaceholder')}
              placeholder="https://example.com/feed.json"
              value={newFeedUrl}
              onChange={(e) => setNewFeedUrl(e.target.value)}
              data-testid="new-feed-url"
            />
          </div>
          <Button type="button" size="sm" onClick={handleAddFeed} data-testid="add-feed-btn">
            <RiAddLine className="size-4" />
            {t(lang, 'addFeedBtn')}
          </Button>

          <div className="divide-y rounded-md border">
            {snapshot.customFeeds.length === 0 ? (
              <div className="px-3 py-3 text-center text-gaku-xs text-muted-foreground">
                {t(lang, 'noCustomFeeds')}
              </div>
            ) : (
              snapshot.customFeeds.map((f) => (
                <div key={f.id} className="flex flex-wrap items-center justify-between gap-2 px-3 py-2 text-gaku-xs">
                  <div className="min-w-0 flex-1">
                    <div className="font-semibold">
                      {f.name} <span className="font-mono text-muted-foreground">({f.id})</span>
                    </div>
                    <div className="truncate font-mono text-muted-foreground">{f.url}</div>
                  </div>
                  <div className="flex items-center gap-2">
                    <input
                      type="checkbox"
                      aria-label={tf(lang, 'toggleFeedAria', { name: f.name })}
                      checked={f.enabled}
                      onChange={(e) => void marketStore.toggleFeed(f.id, e.target.checked)}
                    />
                    <Button
                      type="button"
                      variant="ghost"
                      size="sm"
                      aria-label={tf(lang, 'removeFeedAria', { name: f.name })}
                      onClick={() => setPendingRemoveFeed(f)}
                      data-testid={`remove-feed-${f.id}`}
                    >
                      <RiDeleteBinLine className="size-3.5" />
                    </Button>
                  </div>
                </div>
              ))
            )}
          </div>
        </CardContent>
      </Card>

      <ConfirmDialog
        open={pendingRemoveFeed !== null}
        onOpenChange={(open) => {
          if (!open) setPendingRemoveFeed(null)
        }}
        title={pendingRemoveFeed ? tf(lang, 'confirmRemoveFeedTitle', { name: pendingRemoveFeed.name }) : ''}
        description={pendingRemoveFeed ? tf(lang, 'confirmRemoveFeedDesc', { url: pendingRemoveFeed.url }) : ''}
        confirmLabel={t(lang, 'removeBtn')}
        cancelLabel={t(lang, 'cancelStagedBtn')}
        onConfirm={() => {
          if (pendingRemoveFeed) {
            void marketStore.removeFeed(pendingRemoveFeed.id)
          }
        }}
        dialogTestId="confirm-remove-feed-dialog"
        confirmTestId="confirm-remove-feed-btn"
        cancelTestId="cancel-remove-feed-btn"
      />
    </div>
  )
}
