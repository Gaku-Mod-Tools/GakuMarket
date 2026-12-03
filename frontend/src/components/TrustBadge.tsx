import { RiCheckFill } from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { t, tierLabel } from '@/i18n'
import type { DistributionChannel, ReviewStatus, TrustTier, UiLanguage } from '@/protocol'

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
  lang,
  testIdSuffix,
}: {
  channel: DistributionChannel
  reviewStatus: ReviewStatus
  lang: UiLanguage
  testIdSuffix?: string
}) {
  return (
    <>
      {channel === 'community' ? (
        <Badge
          variant="success"
          data-testid={testIdSuffix ? `channel-badge-${testIdSuffix}` : 'channel-badge-community'}
        >
          <RiCheckFill className="size-3 shrink-0" />
          {t(lang, 'channelCommunity')}
        </Badge>
      ) : (
        <Badge
          variant="outline"
          data-testid={testIdSuffix ? `channel-badge-${testIdSuffix}` : 'channel-badge-author'}
        >
          {t(lang, 'channelAuthor')}
        </Badge>
      )}
      {reviewStatus === 'unreviewed' && (
        <Badge
          variant="secondary"
          data-testid={testIdSuffix ? `unreviewed-badge-${testIdSuffix}` : 'unreviewed-badge'}
        >
          {t(lang, 'unreviewedBadge')}
        </Badge>
      )}
    </>
  )
}
