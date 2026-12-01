import * as React from 'react'
import { RiAddLine, RiDeleteBinLine, RiLockFill, RiSave3Fill } from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { t } from '@/i18n'
import type { MarketSnapshot, ProxyMode, UiLanguage } from '@/protocol'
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

  return (
    <div className="space-y-4">
      {/* Language & Network Settings */}
      <Card>
        <CardHeader className="pb-2">
          <CardTitle className="text-gaku-md">{t(lang, 'networkTitle')}</CardTitle>
          <CardDescription>{t(lang, 'patSecurityNote')}</CardDescription>
        </CardHeader>
        <CardContent className="space-y-3">
          <div className="grid gap-3 sm:grid-cols-2">
            <label className="space-y-1 text-gaku-xs">
              <span className="block text-muted-foreground">{t(lang, 'languageLabel')}</span>
              <select
                className="h-gaku-control w-full rounded-md border border-input bg-background px-2.5 text-gaku-sm"
                value={lang}
                onChange={(e) => void marketStore.updateSettings({ language: e.target.value as UiLanguage })}
                data-testid="language-select"
              >
                <option value="zh-CN">简体中文 (zh-CN)</option>
                <option value="en">English (en)</option>
                <option value="ja">日本語 (ja)</option>
              </select>
            </label>

            <label className="space-y-1 text-gaku-xs">
              <span className="block text-muted-foreground">{t(lang, 'proxyModeLabel')}</span>
              <select
                className="h-gaku-control w-full rounded-md border border-input bg-background px-2.5 text-gaku-sm"
                value={proxyMode}
                onChange={(e) => setProxyMode(e.target.value as ProxyMode)}
                data-testid="proxy-mode-select"
              >
                <option value="system">System Proxy</option>
                <option value="direct">Direct (No Proxy)</option>
                <option value="http">HTTP Proxy</option>
                <option value="socks5">SOCKS5 Proxy</option>
              </select>
            </label>
          </div>

          {(proxyMode === 'http' || proxyMode === 'socks5') && (
            <div className="grid gap-3 sm:grid-cols-3">
              <Input
                className="sm:col-span-2"
                placeholder="127.0.0.1"
                value={proxyHost}
                onChange={(e) => setProxyHost(e.target.value)}
                data-testid="proxy-host-input"
              />
              <Input
                type="number"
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
              placeholder="feed-id"
              value={newFeedId}
              onChange={(e) => setNewFeedId(e.target.value)}
              data-testid="new-feed-id"
            />
            <Input
              placeholder="Display Name"
              value={newFeedName}
              onChange={(e) => setNewFeedName(e.target.value)}
              data-testid="new-feed-name"
            />
            <Input
              className="sm:col-span-2"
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

          <div className="space-y-2">
            {snapshot.customFeeds.map((f) => (
              <div key={f.id} className="flex flex-wrap items-center justify-between gap-2 rounded border px-3 py-2 text-gaku-xs">
                <div className="min-w-0 flex-1">
                  <div className="font-semibold">
                    {f.name} <span className="font-mono text-muted-foreground">({f.id})</span>
                  </div>
                  <div className="truncate font-mono text-muted-foreground">{f.url}</div>
                </div>
                <div className="flex items-center gap-2">
                  <input
                    type="checkbox"
                    checked={f.enabled}
                    onChange={(e) => void marketStore.toggleFeed(f.id, e.target.checked)}
                  />
                  <Button
                    type="button"
                    variant="ghost"
                    size="sm"
                    onClick={() => void marketStore.removeFeed(f.id)}
                    data-testid={`remove-feed-${f.id}`}
                  >
                    <RiDeleteBinLine className="size-3.5" />
                  </Button>
                </div>
              </div>
            ))}
          </div>
        </CardContent>
      </Card>
    </div>
  )
}
