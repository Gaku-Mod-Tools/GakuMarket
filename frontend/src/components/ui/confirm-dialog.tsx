import * as React from 'react'
import * as Dialog from '@radix-ui/react-dialog'
import { Button } from '@/components/ui/button'
import { cn } from '@/lib/utils'

export interface ConfirmDialogProps {
  open: boolean
  onOpenChange: (open: boolean) => void
  title: string
  description: string
  confirmLabel: string
  cancelLabel: string
  confirmVariant?: 'destructive' | 'default'
  onConfirm: () => void
  children?: React.ReactNode
  contentClassName?: string
  dialogTestId?: string
  confirmTestId?: string
  cancelTestId?: string
}

export function ConfirmDialog({
  open,
  onOpenChange,
  title,
  description,
  confirmLabel,
  cancelLabel,
  confirmVariant = 'destructive',
  onConfirm,
  children,
  contentClassName,
  dialogTestId = 'confirm-dialog',
  confirmTestId = 'confirm-dialog-confirm',
  cancelTestId = 'confirm-dialog-cancel',
}: ConfirmDialogProps) {
  return (
    <Dialog.Root open={open} onOpenChange={onOpenChange}>
      <Dialog.Portal>
        <Dialog.Overlay className="fixed inset-0 z-50 bg-black/60" />
        <Dialog.Content
          role="alertdialog"
          aria-modal="true"
          data-testid={dialogTestId}
          className={cn(
            'fixed left-1/2 top-1/2 z-50 w-[calc(100%-2rem)] max-w-md -translate-x-1/2 -translate-y-1/2 rounded-md border bg-card p-5 text-card-foreground shadow-lg focus:outline-none',
            contentClassName,
          )}
        >
          <Dialog.Title className="text-gaku-md font-semibold text-foreground">{title}</Dialog.Title>
          <Dialog.Description className="mt-2 text-gaku-xs leading-relaxed text-muted-foreground">
            {description}
          </Dialog.Description>
          {children && <div className="mt-3">{children}</div>}
          <div className="mt-4 flex justify-end gap-2">
            <Button
              type="button"
              variant="outline"
              size="sm"
              onClick={() => onOpenChange(false)}
              data-testid={cancelTestId}
            >
              {cancelLabel}
            </Button>
            <Button
              type="button"
              variant={confirmVariant}
              size="sm"
              onClick={() => {
                onConfirm()
                onOpenChange(false)
              }}
              data-testid={confirmTestId}
            >
              {confirmLabel}
            </Button>
          </div>
        </Dialog.Content>
      </Dialog.Portal>
    </Dialog.Root>
  )
}
