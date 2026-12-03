import * as React from 'react'
import { RiPlugLine } from '@remixicon/react'
import { cn } from '@/lib/utils'
import type { CatalogEntry } from '@/protocol'

const DARK_THEME_INDICES = new Set([0, 1, 4])

export function isDarkAppearanceTheme(theme?: number): boolean {
  return DARK_THEME_INDICES.has(theme ?? 0)
}

export function PluginIcon({
  entry,
  isDarkTheme,
  className,
  testId,
}: {
  entry: Pick<CatalogEntry, 'iconUrl' | 'iconDarkUrl' | 'name'>
  isDarkTheme: boolean
  className?: string
  testId?: string
}) {
  const src = isDarkTheme
    ? (entry.iconDarkUrl || entry.iconUrl || '')
    : (entry.iconUrl || entry.iconDarkUrl || '')
  const [failed, setFailed] = React.useState(false)

  React.useEffect(() => {
    setFailed(false)
  }, [src])

  return (
    <div
      className={cn(
        'flex size-10 shrink-0 items-center justify-center overflow-hidden rounded-md border bg-muted/40',
        className,
      )}
      data-testid={testId}
    >
      {src && !failed ? (
        <img
          src={src}
          alt={entry.name}
          className="size-6 object-contain"
          loading="lazy"
          onError={() => setFailed(true)}
        />
      ) : (
        <RiPlugLine className="size-5 text-muted-foreground" aria-hidden="true" />
      )}
    </div>
  )
}
