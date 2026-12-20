// One file-dialog host per WASI reactor. Initiates the browser file picker
// synchronously inside the user-gesture call stack to preserve transient user
// activation, reads selected File objects into Base64 without fabricating local
// paths, and reports Accepted, Cancelled, PermissionDenied, Unsupported, or Failed.

const RESULT_ACCEPTED = 1;
const RESULT_CANCELLED = 2;
const RESULT_FAILED = 3;
const RESULT_PERMISSION_DENIED = 4;

function bytesToBase64(bytes) {
  let binary = '';
  const chunk = 0x8000;
  for (let i = 0; i < bytes.length; i += chunk) {
    binary += String.fromCharCode(...bytes.subarray(i, i + chunk));
  }
  return btoa(binary);
}

function buildPickerTypes(acceptCsv) {
  if (!acceptCsv) return undefined;
  const extensions = acceptCsv
    .split(',')
    .map(ext => ext.trim())
    .filter(ext => ext.startsWith('.') && ext.length > 1);
  if (extensions.length === 0) return undefined;
  return [{ description: 'Allowed files', accept: { 'application/octet-stream': extensions } }];
}

export function createFileDialogHost({
  document = globalThis.document,
  showOpenFilePicker = globalThis.showOpenFilePicker,
} = {}) {
  const decoder = new TextDecoder();
  const encoder = new TextEncoder();
  const active = new Map();
  let api;
  let attached = false;
  let disposed = false;

  function isAvailable() {
    return (
      !disposed &&
      (typeof showOpenFilePicker === 'function' ||
        (document != null && typeof document.createElement === 'function'))
    );
  }

  function withUtf8(str, fn) {
    const bytes = encoder.encode(str || '');
    if (bytes.length === 0) return fn(0, 0);
    const ptr = api.nativeapi_file_dialog_alloc(bytes.length);
    if (!ptr) return fn(0, 0);
    try {
      new Uint8Array(api.memory.buffer, ptr, bytes.length).set(bytes);
      return fn(ptr, bytes.length);
    } finally {
      api.nativeapi_file_dialog_free(ptr);
    }
  }

  function complete(requestId, result, error = '') {
    const entry = active.get(requestId);
    if (!entry || entry.done) return;
    entry.done = true;
    active.delete(requestId);
    if (entry.cleanup) entry.cleanup();
    if (!attached || disposed || !api) return;
    withUtf8(error, (errPtr, errLen) => {
      api.nativeapi_file_dialog_complete(requestId, result, errPtr, errLen);
    });
  }

  async function deliverFiles(requestId, files) {
    const entry = active.get(requestId);
    if (!entry || entry.done || !attached || disposed || !api) return;
    try {
      for (const file of files) {
        const buffer = await file.arrayBuffer();
        if (entry.done || !attached || disposed || !api) return;
        const b64 = bytesToBase64(new Uint8Array(buffer));
        withUtf8(file.name || '', (namePtr, nameLen) => {
          withUtf8(file.type || '', (mimePtr, mimeLen) => {
            withUtf8(b64, (b64Ptr, b64Len) => {
              api.nativeapi_file_dialog_add_file(
                requestId,
                namePtr,
                nameLen,
                mimePtr,
                mimeLen,
                b64Ptr,
                b64Len,
              );
            });
          });
        });
      }
      complete(requestId, RESULT_ACCEPTED);
    } catch (err) {
      complete(requestId, RESULT_FAILED, err?.message || 'Failed to read selected file');
    }
  }

  function open(requestId, multiple, acceptPtr, acceptLen) {
    if (!isAvailable() || !api) return 0;
    let acceptCsv = '';
    if (acceptLen > 0) {
      try {
        acceptCsv = decoder.decode(new Uint8Array(api.memory.buffer, acceptPtr, acceptLen));
      } catch {
        return 0;
      }
    }

    const entry = { done: false, cleanup: null };
    active.set(requestId, entry);

    if (typeof showOpenFilePicker === 'function') {
      const options = { multiple: Boolean(multiple) };
      const types = buildPickerTypes(acceptCsv);
      if (types) options.types = types;
      let promise;
      try {
        promise = showOpenFilePicker(options);
      } catch (err) {
        const name = err?.name || '';
        const status =
          name === 'NotAllowedError' || name === 'SecurityError'
            ? RESULT_PERMISSION_DENIED
            : name === 'AbortError'
              ? RESULT_CANCELLED
              : RESULT_FAILED;
        complete(requestId, status, status === RESULT_CANCELLED ? '' : err?.message || '');
        return 1;
      }
      Promise.resolve(promise).then(
        async handles => {
          if (entry.done) return;
          try {
            const files = await Promise.all(handles.map(handle => handle.getFile()));
            await deliverFiles(requestId, files);
          } catch (err) {
            complete(requestId, RESULT_FAILED, err?.message || 'Failed to read selected file');
          }
        },
        err => {
          const name = err?.name || '';
          if (name === 'AbortError') {
            complete(requestId, RESULT_CANCELLED);
          } else if (name === 'NotAllowedError' || name === 'SecurityError') {
            complete(requestId, RESULT_PERMISSION_DENIED, err?.message || 'Permission denied');
          } else {
            complete(requestId, RESULT_FAILED, err?.message || 'File picker failed');
          }
        },
      );
      return 1;
    }

    try {
      const input = document.createElement('input');
      input.type = 'file';
      input.multiple = Boolean(multiple);
      if (acceptCsv) input.accept = acceptCsv;
      input.style.display = 'none';
      const onChange = () => {
        const files = Array.from(input.files || []);
        if (files.length === 0) {
          complete(requestId, RESULT_CANCELLED);
        } else {
          deliverFiles(requestId, files);
        }
      };
      const onCancel = () => complete(requestId, RESULT_CANCELLED);
      entry.cleanup = () => {
        input.removeEventListener('change', onChange);
        input.removeEventListener('cancel', onCancel);
        if (input.parentNode) input.parentNode.removeChild(input);
      };
      input.addEventListener('change', onChange, { once: true });
      input.addEventListener('cancel', onCancel, { once: true });
      if (document.body) document.body.appendChild(input);
      input.click();
      return 1;
    } catch {
      active.delete(requestId);
      return 0;
    }
  }

  function cancel(requestId) {
    const entry = active.get(requestId);
    if (!entry) return;
    entry.done = true;
    active.delete(requestId);
    if (entry.cleanup) entry.cleanup();
  }

  return {
    imports: {
      open,
      cancel,
    },
    isAvailable,
    attach(instance) {
      if (disposed || attached || !isAvailable()) return false;
      api = instance.exports;
      attached = Boolean(api.nativeapi_file_dialog_attach());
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
      if (wasAttached && current?.nativeapi_file_dialog_detach) {
        current.nativeapi_file_dialog_detach();
      }
    },
  };
}
