// One URL-opener host per WASI reactor. Opens web-safe external links
// (http:, https:, mailto:, tel:, sms:) synchronously inside the user-gesture
// call stack using window.open(..., '_blank', 'noopener,noreferrer') or a
// synthetic anchor click.

const ALLOWED_SCHEMES = new Set(['http:', 'https:', 'mailto:', 'tel:', 'sms:']);

function extractScheme(url) {
  const index = url.indexOf(':');
  if (index <= 0) return '';
  return url.slice(0, index + 1).toLowerCase();
}

export function createUrlOpenerHost({
  window = globalThis.window,
  document = globalThis.document,
} = {}) {
  const decoder = new TextDecoder();
  let api;
  let attached = false;
  let disposed = false;

  function isAvailable() {
    return (
      !disposed &&
      (typeof window?.open === 'function' ||
        (document != null && typeof document.createElement === 'function'))
    );
  }

  function open(ptr, length) {
    if (!isAvailable() || !api || !ptr || !length) return 0;
    let url;
    try {
      url = decoder.decode(new Uint8Array(api.memory.buffer, ptr, length));
    } catch {
      return 0;
    }
    const scheme = extractScheme(url);
    if (!ALLOWED_SCHEMES.has(scheme)) return 0;

    try {
      if (scheme === 'http:' || scheme === 'https:') {
        if (typeof window?.open === 'function') {
          // Per HTML standard, window.open with 'noopener' returns null even on
          // success; only treat an explicit false return or thrown error as failure.
          const opened = window.open(url, '_blank', 'noopener,noreferrer');
          return opened === false ? 0 : 1;
        }
      }
      if (document && typeof document.createElement === 'function') {
        const anchor = document.createElement('a');
        anchor.href = url;
        if (scheme === 'http:' || scheme === 'https:') {
          anchor.target = '_blank';
          anchor.rel = 'noopener noreferrer';
        }
        anchor.style.display = 'none';
        if (document.body) document.body.appendChild(anchor);
        anchor.click();
        if (anchor.parentNode) anchor.parentNode.removeChild(anchor);
        return 1;
      }
      if (typeof window?.open === 'function') {
        const opened = window.open(url, '_self');
        return opened === false ? 0 : 1;
      }
    } catch {
      return 0;
    }
    return 0;
  }

  return {
    imports: {
      open,
    },
    isAvailable,
    attach(instance) {
      if (disposed || attached || !isAvailable()) return false;
      api = instance.exports;
      attached = Boolean(api.nativeapi_url_opener_attach());
      if (!attached) api = undefined;
      return attached;
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      const current = api;
      const wasAttached = attached;
      attached = false;
      api = undefined;
      if (wasAttached && current?.nativeapi_url_opener_detach) {
        current.nativeapi_url_opener_detach();
      }
    },
  };
}
