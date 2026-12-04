import { RiCheckFill } from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/components/ui/tooltip'
import { t, tierLabel } from '@/i18n'
import { resolveEntryCompatibility } from '@/lib/catalogUtils'
import type { CatalogEntry, DistributionChannel, MarketSnapshot, ReviewStatus, TrustTier, UiLanguage } from '@/protocol'

export function TrustBadge({ tier, lang }: { tier: TrustTier; lang: UiLanguage }) {
  const variant =
    tier === 'official'
      ? 'success'
      : tier === 'curated'
        ? 'default'
        : tier === 'custom-feed'
          ? 'secondary'
          : tier === 'github-discovered'
            ? 'warning'
            : 'muted'

  return (
    <Badge variant={variant} data-testid={`trust-badge-${tier}`}>
      {tierLabel(lang, tier)}
    </Badge>
  )
}

export function ChannelReviewBadges({
  channel,
  reviewStatus,
  entry,
  snapshot,
  lang,
  testIdSuffix,
}: {
  channel: DistributionChannel
  reviewStatus: ReviewStatus
  entry?: CatalogEntry
  snapshot?: MarketSnapshot
  lang: UiLanguage
  testIdSuffix?: string
}) {
  const isUnreviewed = reviewStatus === 'unreviewed' || Boolean(entry?.unreviewed)
  const compatVerdict =
    entry && snapshot
      ? resolveEntryCompatibility(entry, snapshot, lang)
      : reviewStatus === 'reviewed'
        ? {
            status: 'compatible' as const,
            source: 'manifest' as const,
            tooltip: t(lang, 'compatFallbackManifestDefault'),
          }
        : null

  const unreviewedBadgeEl = (
    <Badge
      variant="secondary"
      title={compatVerdict?.tooltip}
      data-testid={testIdSuffix ? `unreviewed-badge-${testIdSuffix}` : 'unreviewed-badge'}
    >
      {t(lang, 'unreviewedBadge')}
    </Badge>
  )

  return (
    <>
      {channel === 'community' && (
        <Badge
          variant="success"
          data-testid={testIdSuffix ? `channel-badge-${testIdSuffix}` : 'channel-badge-community'}
        >
          <RiCheckFill className="size-3 shrink-0" />
          {t(lang, 'channelCommunity')}
        </Badge>
      )}
      {isUnreviewed &&
        (compatVerdict ? (
          <Tooltip>
            <TooltipTrigger render={<span className="inline-flex" />}>{unreviewedBadgeEl}</TooltipTrigger>
            <TooltipContent data-testid={testIdSuffix ? `compat-tooltip-${testIdSuffix}` : 'compat-tooltip'}>
              {compatVerdict.tooltip}
            </TooltipContent>
          </Tooltip>
        ) : (
          unreviewedBadgeEl
        ))}
      {compatVerdict && (!isUnreviewed || compatVerdict.status === 'conflict') && (
        <Tooltip>
          <TooltipTrigger render={<span className="inline-flex" />}>
            <Badge
              variant={compatVerdict.status === 'conflict' ? 'warning' : 'outline'}
              title={compatVerdict.tooltip}
              data-testid={testIdSuffix ? `compat-badge-${testIdSuffix}` : 'compat-badge'}
            >
              {compatVerdict.status === 'conflict'
                ? t(lang, 'conflictBadge')
                : compatVerdict.status === 'unknown'
                  ? t(lang, 'compatUnknownBadge')
                  : t(lang, 'compatibleBadge')}
            </Badge>
          </TooltipTrigger>
          <TooltipContent data-testid={testIdSuffix ? `compat-tooltip-${testIdSuffix}` : 'compat-tooltip'}>
            {compatVerdict.tooltip}
          </TooltipContent>
        </Tooltip>
      )}
    </>
  )
}
