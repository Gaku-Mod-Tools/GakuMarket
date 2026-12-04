import Markdown, { type Components } from 'react-markdown'
import remarkGfm from 'remark-gfm'
import { cn } from '@/lib/utils'
import { marketStore } from '@/store'

function parseSafeUrl(raw: string | undefined, allowedProtocols: ReadonlyArray<string>): string | null {
  if (!raw) return null
  const trimmed = raw.trim()
  if (!trimmed) return null
  try {
    const parsed = new URL(trimmed)
    return allowedProtocols.includes(parsed.protocol.toLowerCase()) ? trimmed : null
  } catch {
    return null
  }
}

const markdownComponents: Components = {
  h1: ({ children }) => (
    <h1 className="mt-3 border-b border-border pb-1 text-gaku-md font-semibold text-foreground first:mt-0 mb-2">
      {children}
    </h1>
  ),
  h2: ({ children }) => (
    <h2 className="mt-3 border-b border-border/60 pb-1 text-gaku-base font-semibold text-foreground first:mt-0 mb-1.5">
      {children}
    </h2>
  ),
  h3: ({ children }) => (
    <h3 className="mt-2.5 text-gaku-sm font-semibold text-foreground first:mt-0 mb-1">
      {children}
    </h3>
  ),
  h4: ({ children }) => (
    <h4 className="mt-2 text-gaku-xs font-semibold text-foreground first:mt-0 mb-1">
      {children}
    </h4>
  ),
  p: ({ children }) => (
    <p className="my-1.5 text-gaku-xs leading-relaxed text-foreground first:mt-0 last:mb-0">
      {children}
    </p>
  ),
  ul: ({ className, children }) => (
    <ul
      className={cn(
        'my-1.5 space-y-0.5 text-gaku-xs text-foreground first:mt-0 last:mb-0',
        className?.includes('contains-task-list') ? 'list-none pl-1' : 'list-disc pl-5',
      )}
    >
      {children}
    </ul>
  ),
  ol: ({ children }) => (
    <ol className="my-1.5 list-decimal space-y-0.5 pl-5 text-gaku-xs text-foreground first:mt-0 last:mb-0">
      {children}
    </ol>
  ),
  li: ({ className, children }) => (
    <li className={cn('leading-relaxed', className?.includes('task-list-item') && 'list-none')}>
      {children}
    </li>
  ),
  input: ({ type, checked }) => {
    if (type !== 'checkbox') return null
    return (
      <input
        type="checkbox"
        checked={Boolean(checked)}
        disabled
        readOnly
        className="mr-1.5 h-3.5 w-3.5 rounded border-border align-middle accent-primary"
      />
    )
  },
  blockquote: ({ children }) => (
    <blockquote className="my-2 border-l-2 border-primary/50 bg-muted/40 py-1 pl-3 pr-2 text-gaku-xs text-muted-foreground first:mt-0 last:mb-0">
      {children}
    </blockquote>
  ),
  pre: ({ children }) => (
    <pre className="my-2 overflow-x-auto rounded border border-border bg-muted/50 p-2.5 font-mono text-gaku-xs leading-snug text-foreground first:mt-0 last:mb-0 [&_code]:border-0 [&_code]:bg-transparent [&_code]:p-0 [&_code]:text-inherit">
      {children}
    </pre>
  ),
  code: ({ className, children }) => (
    <code
      className={cn(
        'rounded border border-border/60 bg-muted/50 px-1 py-0.5 font-mono text-gaku-micro text-foreground',
        className,
      )}
    >
      {children}
    </code>
  ),
  table: ({ children }) => (
    <div className="my-2 overflow-x-auto rounded border border-border first:mt-0 last:mb-0">
      <table className="w-full border-collapse text-left text-gaku-xs text-foreground">
        {children}
      </table>
    </div>
  ),
  thead: ({ children }) => <thead className="border-b border-border bg-muted/50">{children}</thead>,
  tr: ({ children }) => <tr className="border-b border-border last:border-b-0 even:bg-muted/20">{children}</tr>,
  th: ({ children }) => (
    <th className="border-r border-border px-2.5 py-1.5 font-semibold text-foreground last:border-r-0">
      {children}
    </th>
  ),
  td: ({ children }) => (
    <td className="border-r border-border px-2.5 py-1.5 text-foreground last:border-r-0">
      {children}
    </td>
  ),
  hr: () => <hr className="my-3 border-border" />,
  del: ({ children }) => <del className="text-muted-foreground line-through">{children}</del>,
  strong: ({ children }) => <strong className="font-semibold text-foreground">{children}</strong>,
  a: ({ href, children }) => {
    const safeHref = parseSafeUrl(href, ['http:', 'https:'])
    if (!safeHref) {
      return <span>{children}</span>
    }
    return (
      <a
        href={safeHref}
        title={safeHref}
        rel="noopener noreferrer"
        className="text-primary underline underline-offset-2 hover:opacity-80"
        onClick={(e) => {
          e.preventDefault()
          void marketStore.openExternalUrl(safeHref)
        }}
      >
        {children}
      </a>
    )
  },
  img: ({ src, alt }) => {
    const safeSrc = parseSafeUrl(src, ['https:'])
    if (!safeSrc) {
      return alt ? (
        <span className="inline-block rounded border border-border bg-muted/40 px-1.5 py-0.5 text-gaku-xs text-muted-foreground">
          {alt}
        </span>
      ) : null
    }
    return (
      <img
        src={safeSrc}
        alt={alt ?? ''}
        loading="lazy"
        className="my-2 max-w-full rounded border border-border"
      />
    )
  },
}

export interface MarkdownViewProps {
  content: string
  className?: string
  testId?: string
}

export function MarkdownView({ content, className, testId }: MarkdownViewProps) {
  return (
    <div className={cn('min-w-0 break-words text-gaku-xs text-foreground', className)} data-testid={testId}>
      <Markdown remarkPlugins={[remarkGfm]} components={markdownComponents}>
        {content}
      </Markdown>
    </div>
  )
}
