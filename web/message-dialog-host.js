// One message-dialog host per WASI reactor. Prefers an HTML <dialog> modal
// when DOM is available (supporting 1-3 buttons and programmatic dismissal),
// and falls back to window.confirm / window.alert in minimal hosts.

const RESULT_PRIMARY = 1;
const RESULT_SECONDARY = 2;
const RESULT_CLOSE = 3;

export function createMessageDialogHost({
  document = globalThis.document,
  confirm = typeof globalThis.window?.confirm === 'function'
    ? text => globalThis.window.confirm(text)
    : typeof globalThis.confirm === 'function'
      ? text => globalThis.confirm(text)
      : undefined,
  alert = typeof globalThis.window?.alert === 'function'
    ? text => globalThis.window.alert(text)
    : typeof globalThis.alert === 'function'
      ? text => globalThis.alert(text)
      : undefined,
} = {}) {
  const decoder = new TextDecoder();
  const active = new Map();
  let api;
  let attached = false;
  let disposed = false;

  function hasDomDialog() {
    if (!document || typeof document.createElement !== 'function') return false;
    try {
      const probe = document.createElement('dialog');
      return typeof probe?.showModal === 'function';
    } catch {
      return false;
    }
  }

  function isAvailable() {
    return !disposed && (hasDomDialog() || typeof confirm === 'function' || typeof alert === 'function');
  }

  function readUtf8(ptr, length) {
    if (!ptr || !length) return '';
    return decoder.decode(new Uint8Array(api.memory.buffer, ptr, length));
  }

  function complete(requestId, result) {
    const entry = active.get(requestId);
    if (entry) {
      if (entry.done) return;
      entry.done = true;
      active.delete(requestId);
      if (entry.cleanup) entry.cleanup();
    }
    if (!attached || disposed || !api) return;
    api.nativeapi_message_dialog_complete(requestId, result);
  }

  function open(
    requestId,
    titlePtr,
    titleLen,
    messagePtr,
    messageLen,
    primaryPtr,
    primaryLen,
    secondaryPtr,
    secondaryLen,
    closePtr,
    closeLen,
    defaultButton,
  ) {
    if (!isAvailable() || !api) return 0;
    let title;
    let message;
    let primary;
    let secondary;
    let closeLabel;
    try {
      title = readUtf8(titlePtr, titleLen);
      message = readUtf8(messagePtr, messageLen);
      primary = readUtf8(primaryPtr, primaryLen);
      secondary = readUtf8(secondaryPtr, secondaryLen);
      closeLabel = readUtf8(closePtr, closeLen);
    } catch {
      return 0;
    }

    if (hasDomDialog() && document.body) {
      try {
        const dialog = document.createElement('dialog');
        dialog.setAttribute('data-nativeapi-dialog', String(requestId));
        dialog.style.maxWidth = '420px';
        dialog.style.width = 'calc(100% - 32px)';
        dialog.style.padding = '20px';
        dialog.style.borderRadius = '12px';
        dialog.style.border = '1px solid rgba(128, 128, 128, 0.35)';
        dialog.style.boxShadow = '0 16px 40px rgba(0, 0, 0, 0.24)';

        if (title) {
          const heading = document.createElement('h2');
          heading.textContent = title;
          heading.style.margin = '0 0 8px 0';
          heading.style.fontSize = '16px';
          heading.style.fontWeight = '600';
          dialog.appendChild(heading);
        }

        if (message) {
          const body = document.createElement('p');
          body.textContent = message;
          body.style.margin = '0 0 16px 0';
          body.style.fontSize = '14px';
          body.style.whiteSpace = 'pre-wrap';
          dialog.appendChild(body);
        }

        const actions = document.createElement('div');
        actions.style.display = 'flex';
        actions.style.justifyContent = 'flex-end';
        actions.style.gap = '8px';

        const entries = [
          { label: closeLabel, result: RESULT_CLOSE },
          { label: secondary, result: RESULT_SECONDARY },
          { label: primary, result: RESULT_PRIMARY },
        ].filter(item => item.label);

        if (entries.length === 0) {
          entries.push({ label: 'OK', result: RESULT_CLOSE });
        }

        const entry = { done: false, cleanup: null };
        const onCancel = event => {
          event.preventDefault();
          complete(requestId, RESULT_CLOSE);
        };
        entry.cleanup = () => {
          dialog.removeEventListener('cancel', onCancel);
          if (dialog.open) {
            try {
              dialog.close();
            } catch {
              // Ignore already-closed dialog errors.
            }
          }
          if (dialog.parentNode) dialog.parentNode.removeChild(dialog);
        };

        for (const item of entries) {
          const button = document.createElement('button');
          button.type = 'button';
          button.textContent = item.label;
          button.style.padding = '6px 14px';
          button.style.borderRadius = '6px';
          button.style.cursor = 'pointer';
          if (item.result === defaultButton) {
            button.autofocus = true;
            button.style.fontWeight = '600';
          }
          button.addEventListener('click', () => complete(requestId, item.result), { once: true });
          actions.appendChild(button);
        }

        dialog.appendChild(actions);
        dialog.addEventListener('cancel', onCancel);
        active.set(requestId, entry);
        document.body.appendChild(dialog);
        dialog.showModal();
        return 1;
      } catch {
        active.delete(requestId);
        // Fall through to confirm/alert if DOM dialog fails.
      }
    }

    const promptText = title && message ? `${title}\n\n${message}` : title || message;
    if (primary && closeLabel && typeof confirm === 'function') {
      const accepted = Boolean(confirm(promptText));
      complete(requestId, accepted ? RESULT_PRIMARY : RESULT_CLOSE);
      return 1;
    }
    if (typeof alert === 'function') {
      alert(promptText);
      complete(requestId, primary && !closeLabel ? RESULT_PRIMARY : RESULT_CLOSE);
      return 1;
    }
    return 0;
  }

  function close(requestId) {
    const entry = active.get(requestId);
    if (!entry) return;
    entry.done = true;
    active.delete(requestId);
    if (entry.cleanup) entry.cleanup();
  }

  return {
    imports: {
      open,
      close,
    },
    isAvailable,
    attach(instance) {
      if (disposed || attached || !isAvailable()) return false;
      api = instance.exports;
      attached = Boolean(api.nativeapi_message_dialog_attach());
      if (!attached) api = undefined;
      return attached;
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      for (const entry of active.values()) {
        entry.done = true;
        if (entry.cleanup) entry.cleanup();
      }
      active.clear();
      const current = api;
      const wasAttached = attached;
      attached = false;
      api = undefined;
      if (wasAttached && current?.nativeapi_message_dialog_detach) {
        current.nativeapi_message_dialog_detach();
      }
    },
  };
}
