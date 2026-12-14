// One host per WASI reactor. Window identity, stacking and geometry live in
// NativeAPI. This adapter presents the frame and forwards user gestures.
export function createWindowHost(root) {
  const document = root.ownerDocument;
  const decoder = new TextDecoder();
  const windows = new Map();
  let api;
  let observer;

  function element(tag, name, parent) {
    const node = document.createElement(tag);
    node.className = 'nativeapi-' + name;
    parent.append(node);
    return node;
  }

  function button(parent, name, glyph, action) {
    const node = element('button', name, parent);
    node.type = 'button';
    node.textContent = glyph;
    node.setAttribute('aria-label', name);
    node.addEventListener('click', action);
    return node;
  }

  function gesture(handle, view, resize) {
    let start;
    handle.addEventListener('pointerdown', event => {
      if (event.button !== 0 || !event.isPrimary || event.target.closest('button') ||
          view.maximized || !(resize ? view.resizable : view.movable)) return;
      event.preventDefault();
      handle.setPointerCapture(event.pointerId);
      start = { ...view.bounds, clientX: event.clientX, clientY: event.clientY, id: event.pointerId };
    });
    handle.addEventListener('pointermove', event => {
      if (!start || event.pointerId !== start.id) return;
      const dx = event.clientX - start.clientX;
      const dy = event.clientY - start.clientY;
      let { x, y, width, height } = start;
      if (resize) {
        width = Math.max(140, width + dx);
        height = Math.max(64, height + dy);
      } else {
        // Keep part of the title bar within reach.
        x = Math.max(48 - width, Math.min(root.clientWidth - 48, x + dx));
        y = Math.max(0, Math.min(root.clientHeight - 32, y + dy));
      }
      api.nativeapi_window_frame(view.id, x, y, width, height);
    });
    handle.addEventListener('lostpointercapture', () => { start = undefined; });
  }

  function create(id) {
    const frame = element('section', 'frame', root);
    frame.dataset.windowId = id;
    frame.tabIndex = -1;
    const bar = element('div', 'bar', frame);
    const label = element('span', 'title', bar);
    const minimize = button(bar, 'minimize', '−', () => api.nativeapi_window_minimize(id));
    const maximize = button(bar, 'maximize', '□', () => api.nativeapi_window_maximize(id));
    const close = button(bar, 'close', '×', () => api.nativeapi_window_close(id));
    const content = element('div', 'content', frame);
    const grip = element('div', 'grip', frame);
    const restore = button(shelf, 'restore', '', () => api.nativeapi_window_minimize(id));
    const view = { id, frame, bar, label, minimize, maximize, close, content, grip, restore };
    windows.set(id, view);
    const focus = event => {
      if (!view.focusable) {
        if (event.type === 'focusin') event.target.blur();
        else event.preventDefault();
      } else if (!view.focused) {
        api.nativeapi_window_focus(id);
      }
    };
    frame.addEventListener('pointerdown', focus, true);
    frame.addEventListener('focusin', focus);
    bar.addEventListener('dblclick', event => {
      if (!event.target.closest('button') && !maximize.hidden) api.nativeapi_window_maximize(id);
    });
    gesture(bar, view, false);
    gesture(grip, view, true);
    return view;
  }

  function present(id, ptr, length, x, y, width, height, inset, layer, visible, focused,
                   minimized, maximized, movable, resizable, closable, minimizable, maximizable,
                   controls, focusable) {
    // Memory can grow between calls. Copy the borrowed UTF-8 bytes immediately.
    const title = decoder.decode(new Uint8Array(api.memory.buffer, ptr, length));
    const v = windows.get(id) ?? create(id);
    const activate = focused && !v.focused;
    const deactivate = !focused && v.focused;
    Object.assign(v, { focused, focusable, movable, resizable, maximized, bounds: { x, y, width, height } });
    v.frame.hidden = !visible;
    v.frame.dataset.focused = String(!!focused);
    v.frame.setAttribute('aria-label', title);
    Object.assign(v.frame.style, {
      left: x + 'px', top: y + 'px', width: width + 'px', height: height + 'px', zIndex: layer,
      borderRadius: maximized || !inset ? '0' : '10px',
    });
    v.label.textContent = title;
    v.bar.hidden = !inset;
    v.bar.style.height = inset + 'px';
    v.bar.style.cursor = movable && !maximized ? 'move' : 'default';
    v.content.style.top = inset + 'px';
    v.close.hidden = !controls || !closable;
    v.minimize.hidden = !controls || !minimizable;
    v.maximize.hidden = !controls || (!maximizable && !maximized);
    v.maximize.textContent = maximized ? '❐' : '□';
    v.maximize.setAttribute('aria-label', maximized ? 'unmaximize' : 'maximize');
    v.grip.hidden = !resizable || !!maximized;
    v.restore.hidden = !minimized;
    v.restore.textContent = title || 'Window';
    // Do not synchronously re-enter a guest still updating its window stack.
    if (deactivate) queueMicrotask(() => {
      if (!v.focused && v.frame.contains(document.activeElement)) document.activeElement.blur();
    });
    if (activate) queueMicrotask(() => {
      if (v.focused && v.frame.isConnected && !v.frame.contains(document.activeElement))
        v.frame.focus({ preventScroll: true });
    });
  }

  function remove(id) {
    const view = windows.get(id);
    if (!view) return;
    windows.delete(id);
    view.frame.remove();
    view.restore.remove();
  }

  let shelf;
  return {
    imports: { present, remove },
    attach(instance) {
      if (api) throw new Error('Window host already attached');
      api = instance.exports;
      if (!api.nativeapi_window_attach(root.clientWidth, root.clientHeight)) {
        api = undefined;
        throw new Error('Window host requires a sized root and an unattached reactor');
      }
      root.classList.add('nativeapi-desktop');
      shelf = element('div', 'shelf', root);
      observer = new ResizeObserver(() => api?.nativeapi_window_viewport(root.clientWidth, root.clientHeight));
      observer.observe(root);
    },
    content(id) { return windows.get(id)?.content; },
    dispose() {
      observer?.disconnect();
      api?.nativeapi_window_detach();
      api = undefined;
      shelf?.remove();
      root.classList.remove('nativeapi-desktop');
    },
  };
}
