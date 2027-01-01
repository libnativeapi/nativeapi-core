// One application host per WASI reactor. Reads and observes the browser color
// scheme via window.matchMedia('(prefers-color-scheme: dark)') and reports
// Brightness::Light (1) / Brightness::Dark (2) changes through
// nativeapi_application_brightness_changed(brightness).

const BRIGHTNESS_SYSTEM = 0;
const BRIGHTNESS_LIGHT = 1;
const BRIGHTNESS_DARK = 2;
const DARK_SCHEME_QUERY = '(prefers-color-scheme: dark)';

export function createApplicationHost({
  matchMedia = typeof globalThis.window?.matchMedia === 'function'
    ? query => globalThis.window.matchMedia(query)
    : typeof globalThis.matchMedia === 'function'
      ? query => globalThis.matchMedia(query)
      : undefined,
} = {}) {
  let api;
  let mediaQuery;
  let attached = false;
  let disposed = false;
  let watching = false;

  function ensureMediaQuery() {
    if (disposed || typeof matchMedia !== 'function') return undefined;
    if (!mediaQuery) {
      try {
        mediaQuery = matchMedia(DARK_SCHEME_QUERY);
      } catch {
        mediaQuery = undefined;
      }
    }
    return mediaQuery;
  }

  function isAvailable() {
    return !disposed && typeof matchMedia === 'function';
  }

  function getSystemBrightness() {
    const mq = ensureMediaQuery();
    if (!mq || typeof mq.matches !== 'boolean') return BRIGHTNESS_SYSTEM;
    return mq.matches ? BRIGHTNESS_DARK : BRIGHTNESS_LIGHT;
  }

  function onMediaChange(event) {
    if (!attached || disposed || !api) return;
    const isDark = typeof event?.matches === 'boolean' ? event.matches : Boolean(mediaQuery?.matches);
    api.nativeapi_application_brightness_changed(isDark ? BRIGHTNESS_DARK : BRIGHTNESS_LIGHT);
  }

  function unsubscribe() {
    if (!watching || !mediaQuery) {
      watching = false;
      return;
    }
    watching = false;
    if (typeof mediaQuery.removeEventListener === 'function') {
      mediaQuery.removeEventListener('change', onMediaChange);
    } else if (typeof mediaQuery.removeListener === 'function') {
      mediaQuery.removeListener(onMediaChange);
    }
  }

  function setBrightnessWatching(enable) {
    const want = Boolean(enable);
    if (want === watching) return;
    if (!want) {
      unsubscribe();
      return;
    }
    const mq = ensureMediaQuery();
    if (!mq) return;
    if (typeof mq.addEventListener === 'function') {
      mq.addEventListener('change', onMediaChange);
      watching = true;
    } else if (typeof mq.addListener === 'function') {
      mq.addListener(onMediaChange);
      watching = true;
    }
  }

  return {
    imports: {
      get_system_brightness: getSystemBrightness,
      set_brightness_watching: setBrightnessWatching,
    },
    isAvailable,
    attach(instance) {
      if (disposed || attached || !isAvailable()) return false;
      api = instance.exports;
      attached = Boolean(api.nativeapi_application_attach());
      if (!attached) api = undefined;
      return attached;
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      unsubscribe();
      const current = api;
      const wasAttached = attached;
      attached = false;
      api = undefined;
      mediaQuery = undefined;
      if (wasAttached && current?.nativeapi_application_detach) {
        current.nativeapi_application_detach();
      }
    },
  };
}
