// One clipboard host per WASI reactor. Initiates navigator.clipboard.writeText
// synchronously inside the user-gesture call stack so transient user activation
// is preserved, then reports the authorization result once via
// nativeapi_clipboard_complete(requestId, success).
export function createClipboardHost({ clipboard = globalThis.navigator?.clipboard } = {}) {
  const decoder = new TextDecoder();
  let api;
  let attached = false;
  let disposed = false;

  function isAvailable() {
    return !disposed && clipboard != null && typeof clipboard.writeText === 'function';
  }

  function complete(requestId, success) {
    if (!attached || disposed || !api) return;
    api.nativeapi_clipboard_complete(requestId, success ? 1 : 0);
  }

  function writeText(requestId, ptr, length) {
    if (!isAvailable() || !api) return 0;
    let text;
    try {
      text = decoder.decode(new Uint8Array(api.memory.buffer, ptr, length));
    } catch {
      return 0;
    }
    let promise;
    try {
      // Called synchronously within the click/key handler to preserve user activation.
      promise = clipboard.writeText(text);
    } catch {
      return 0;
    }
    if (!promise || typeof promise.then !== 'function') {
      return 0;
    }
    Promise.resolve(promise).then(
      () => complete(requestId, true),
      () => complete(requestId, false),
    );
    return 1;
  }

  return {
    imports: {
      write_text: writeText,
    },
    isAvailable,
    attach(instance) {
      if (disposed || attached || !isAvailable()) return false;
      api = instance.exports;
      attached = Boolean(api.nativeapi_clipboard_attach());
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
      if (wasAttached && current?.nativeapi_clipboard_detach) {
        current.nativeapi_clipboard_detach();
      }
    },
  };
}
