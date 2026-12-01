import { Badge } from '@/components/ui/badge'
import { tierLabel } from '@/i18n'
import type { TrustTier, UiLanguage } from '@/protocol'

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
