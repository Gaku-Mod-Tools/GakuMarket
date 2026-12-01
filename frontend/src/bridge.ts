import { WebView2BridgeCore, isWebView2Available } from '@/bridge/core'
import { MockMarketBridgeClient } from './mock'
import type { MarketBridgeClient, MarketEvents, MarketMethods } from './protocol'

export { isWebView2Available }

export class MarketWebView2Client
  extends WebView2BridgeCore<MarketMethods, MarketEvents>
  implements MarketBridgeClient
{
  readonly kind = 'webview2' as const
}

let client: MarketBridgeClient | null = null

export function getMarketBridge(): MarketBridgeClient | null {
  if (!client) {
    if (isWebView2Available()) client = new MarketWebView2Client()
    else if (import.meta.env.DEV || import.meta.env.MODE === 'preview') client = new MockMarketBridgeClient()
    else return null
  }
  return client
}

export function setMarketBridge(next: MarketBridgeClient | null): void {
  client = next
}

export { MockMarketBridgeClient } from './mock'
