import { RiExternalLinkLine } from '@remixicon/react'
import { useId } from 'react'
import { Button } from '@/components/ui/button'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/components/ui/tooltip'
import { t } from '@/i18n'
import { getRepositoryReleasesUrl } from '@/lib/catalogUtils'
import type { CatalogEntry, UiLanguage } from '@/protocol'
import { marketStore } from '@/store'

export function ExternalDownloadButton({ entry, lang, testId }: {
  entry: CatalogEntry
  lang: UiLanguage
  testId: string
}) {
  const hintId = useId()
  const published = entry.hasPublishedRelease ?? (entry.hasRelease ? true : undefined)
  const url = published ? getRepositoryReleasesUrl(entry.repositoryUrl) : ''
  const unavailableHint = published === false ? 'externalNoRelease'
    : published === undefined ? 'externalReleaseUnconfirmed' : 'externalReleasePageUnavailable'
  const button = (
    <Button
      type="button"
      size="sm"
      disabled={!url}
      onClick={() => void marketStore.openExternalUrl(url)}
      data-testid={testId}
    >
      <RiExternalLinkLine className="size-3.5" aria-hidden="true" />
      {t(lang, 'externalDownloadBtn')}
    </Button>
  )

  if (url) return button
  return (
    <Tooltip>
      <TooltipTrigger
        render={<span tabIndex={0} className="inline-flex rounded-md focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-ring" />}
        aria-describedby={hintId}
        data-testid={`${testId}-hint`}
      >
        {button}
      </TooltipTrigger>
      <TooltipContent id={hintId} role="tooltip">{t(lang, unavailableHint)}</TooltipContent>
    </Tooltip>
  )
}
