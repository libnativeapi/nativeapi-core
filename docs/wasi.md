# WASI compilation

The WASI backend builds the complete C++ API and generated C ABI for
single-threaded WebAssembly System Interface (`wasm32-unknown-wasip1`, no
threads). Shared logic (geometry, layout, handle management,
events, positioning and validation) remains available, while native desktop
services explicitly report unsupported.

By default the output is a standard single-threaded WASI Preview 1 binary with no
SharedArrayBuffer or Emscripten glue. The same `.wasm` runs both in WASI
runtimes (`wasmkit`, `wasmtime`, Node.js `node:wasi`) and in browsers via a
lightweight `wasi_snapshot_preview1` shim (no COOP/COEP headers required).

## Build and test with CMake (WASI sysroot)

Point CMake at any single-threaded WASI sysroot (such as `wasi-sdk` or the
`WASI.sdk` bundled inside Swift's official WebAssembly SDK):

```sh
cmake -S core -B build-wasi \
  -DCMAKE_SYSTEM_NAME=WASI \
  -DCMAKE_C_COMPILER=/path/to/clang \
  -DCMAKE_CXX_COMPILER=/path/to/clang++ \
  -DCMAKE_SYSROOT=/path/to/WASI.sdk \
  -DCMAKE_C_COMPILER_TARGET=wasm32-unknown-wasip1 \
  -DCMAKE_CXX_COMPILER_TARGET=wasm32-unknown-wasip1 \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON
cmake --build build-wasi --parallel
```

The library target propagates C++17. Single-threaded WASI sysroots (including
Swift's `WASI.sdk`) ship `libc++` with `_LIBCPP_HAS_THREADS=0` and `libc++abi`
without C++ exception unwinding or `__cxa_thread_atexit`. All WASI
compatibility stays isolated under `platform/wasi/`:
`platform/wasi/compat/{mutex,thread,memory}` fills in the single-threaded C++
standard library definitions only when `_LIBCPP_HAS_THREADS == 0`, and
`platform/wasi/wasi_runtime.cpp` provides weak runtime stubs while yielding to a
fuller `libc++abi` if one is linked. No `-fno-exceptions`, SwiftPM
`unsafeFlags`, or cross-platform preprocessor guards are needed.

Desktop examples default to disabled on WASI (`NATIVEAPI_BUILD_EXAMPLES=OFF`).
The `wasi_smoke_test` executable links every object in `libnativeapi.a`
(`--whole-archive`) so missing platform symbols fail at link time.

## Build and run from Swift

From `bindings/swift` or a consumer package (such as
`examples/swift_wasi_example`), cross-compile with the matching open-source
Swift toolchain and WebAssembly Swift SDK:

```sh
swiftly run +6.4.2 swift build --swift-sdk swift-6.4.2-RELEASE_wasm
```

`bindings/swift/Package.swift` uses SwiftPM target platform conditions
(`.when(platforms: [.wasi])`), so cross-compiling from macOS or Linux selects
`CNativeAPIPlatformWASI` automatically without host-OS overrides.

## Browser windows (opt-in)

For an interactive application, build a WASI reactor with
`-DNATIVEAPI_WASI_WEB` on the C++ sources and `-mexec-model=reactor` at link
time. Export `nativeapi_window_attach` explicitly to retain the adapter when
linking a static library. Export your application entry point too. The Swift
example uses `__main_argc_argv`. This build requires two additional imports
from `nativeapi_window` and stays alive after the entry point returns.

Load [window-host.css](../web/window-host.css) and give the desktop element a
nonzero width and height. The following uses the example's browser WASI shim.

```js
import { createWindowHost } from './window-host.js';

const host = createWindowHost(document.querySelector('#desktop'));
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_window: host.imports,
});
wasi.initialize(instance);
host.attach(instance);
instance.exports.__main_argc_argv(0, 0);
```

- Use the regular `Window` and `WindowManager` APIs. The first window becomes
  the primary window. To fill the desktop behind floating panels, mark it
  frameless and always-on-bottom, then maximize and show it.
- Coordinates are CSS pixels relative to the desktop. The host renders title
  bars, drag and resize handles, and a restore button for minimized windows.
  NativeAPI tracks bounds, focus, stacking, visibility and close requests.
  Closing from a title bar uses the same cancellable request as `Close()`.
- Mount application content in `host.content(windowId)` using the window ID,
  distinct from the C ABI handle. The element survives hide/show and resize.
  A window's native object is an opaque, borrowed token within the module.
  Only live tokens may be wrapped. No DOM pointer crosses the ABI.
- Call `host.dispose()` before discarding the reactor. This tears down all
  remaining frames and invalidates their wrappers and pending decisions.
  One host manages one reactor at a time.
- These windows stay inside the desktop element. Native views, independent
  browser popups and OS display enumeration remain unavailable.

## Browser file picker (opt-in)

To open files through a browser file picker from a WASI reactor, build with
`-DNATIVEAPI_WASI_WEB` and export `nativeapi_file_dialog_attach`,
`nativeapi_file_dialog_detach`, `nativeapi_file_dialog_alloc`,
`nativeapi_file_dialog_free`, `nativeapi_file_dialog_add_file`, and
`nativeapi_file_dialog_complete`. Load [file-dialog-host.js](../web/file-dialog-host.js)
and attach it when the host exposes `window.showOpenFilePicker` or DOM `<input type="file">`:

```js
import { createFileDialogHost } from './file-dialog-host.js';

const fileDialogHost = createFileDialogHost();
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_file_dialog: fileDialogHost.imports,
});
wasi.initialize(instance);
fileDialogHost.attach(instance);
```

- **Host & mode scope**: Plain WASI commands and hosts without browser picker
  APIs keep `FileDialog::IsSupported() == false`. When attached, `OpenAsync()`
  supports `FileDialogMode::OpenFile` (single selection), `FileDialogMode::OpenFiles`
  (multi-selection), and extension filtering via `SetFileTypes()` (e.g. `.txt`, `.png`,
  or `*` for any file). `SaveFile` and `SelectFolder` report
  `FileDialogResult::Unsupported`.
- **User gesture & outcomes**: `OpenAsync()` triggers the browser picker
  synchronously inside the click handler to preserve transient user activation,
  then invokes the completion callback once. Inspect `GetResult()` to distinguish
  `Accepted`, `Cancelled`, `PermissionDenied` (`NotAllowedError`/`SecurityError`),
  `Unsupported`, and `Failed`.
- **No fabricated paths & lifetime**: Browser hosts never fabricate local paths;
  `GetPaths()` stays empty. Selected files are buffered in memory on the
  `FileDialog` instance and exposed through `GetSelectedFileCount()`,
  `GetSelectedFileName(index)`, `GetSelectedFileMimeType(index)`, and
  `GetSelectedFileDataBase64(index)`. Buffered file data remains valid from the
  `OpenAsync()` callback until `ClearSelectedFiles()`, the next `Open()`/`OpenAsync()`
  call, or `FileDialog` destruction.

Minimal Swift usage:

```swift
import Foundation
import NativeAPI

func pickDocuments(onFiles: @escaping ([(name: String, mime: String, data: Data)]) -> Void) {
  guard FileDialog.isSupported() else { return }
  let dialog = FileDialog(mode: .openFiles)
  _ = dialog.setFileTypes([".txt", ".md"])
  dialog.openAsync { accepted in
    defer {
      dialog.clearSelectedFiles()
      dialog.dispose()
    }
    guard accepted, dialog.result == .accepted else { return }
    var items: [(String, String, Data)] = []
    for index in 0..<dialog.selectedFileCount {
      let name = dialog.getSelectedFileName(index)
      let mime = dialog.getSelectedFileMimeType(index)
      let b64 = dialog.getSelectedFileDataBase64(index)
      if let data = Data(base64Encoded: b64) {
        items.append((name, mime, data))
      }
    }
    onFiles(items)
  }
}
```

## Browser clipboard (opt-in)

To write text through the browser Clipboard API from a WASI reactor, build with
`-DNATIVEAPI_WASI_WEB` and export `nativeapi_clipboard_attach`,
`nativeapi_clipboard_detach`, and `nativeapi_clipboard_complete`. Load
[clipboard-host.js](../web/clipboard-host.js) and attach it only when the host
exposes `navigator.clipboard.writeText`:

```js
import { createClipboardHost } from './clipboard-host.js';

const clipboardHost = createClipboardHost();
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_clipboard: clipboardHost.imports,
});
wasi.initialize(instance);
clipboardHost.attach(instance);
```

- Plain WASI commands and browsers without `navigator.clipboard.writeText`
  (such as insecure contexts) leave `Clipboard::IsSupported()` as `false`.
- `Clipboard::WriteTextAsync()` / `WriteAsync()` calls
  `navigator.clipboard.writeText` synchronously inside the click handler so
  transient user activation is preserved, then invokes the completion callback
  exactly once with `true` on resolution or `false` on permission denial,
  unsupported host, invalid payload, or host disposal (`clipboardHost.dispose()`).
- Synchronous `Clipboard::Write()` / `WriteText()` always return `false` on
  WASI so callers never observe a false positive before browser authorization.

Minimal Swift usage (identical on desktop and browser WASI):

```swift
import NativeAPI

func copyCode(_ text: String, onResult: @escaping (Bool) -> Void) {
  guard Clipboard.shared.isSupported() else {
    onResult(false)
    return
  }
  Clipboard.shared.writeTextAsync(text) { succeeded in
    onResult(succeeded)
  }
}
```

## Browser system brightness (opt-in)

To query and observe the browser's light/dark preference (`prefers-color-scheme`)
from a WASI reactor, build with `-DNATIVEAPI_WASI_WEB` and export
`nativeapi_application_attach`, `nativeapi_application_detach`, and
`nativeapi_application_brightness_changed`. Load
[application-host.js](../web/application-host.js) and attach it when
`window.matchMedia` is available:

```js
import { createApplicationHost } from './application-host.js';

const appHost = createApplicationHost();
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_application: appHost.imports,
});
wasi.initialize(instance);
appHost.attach(instance);
```

- Plain WASI commands and detached hosts keep `Application::GetSystemBrightness()`
  returning `Brightness::System`.
- When attached, `Application::GetSystemBrightness()` queries
  `window.matchMedia('(prefers-color-scheme: dark)')`, returning
  `Brightness::Light` or `Brightness::Dark`, and `Application` listeners receive
  `ApplicationSystemBrightnessChangedEvent` whenever the browser preference changes.

## Browser message dialogs (opt-in)

To show alert and confirmation dialogs from a WASI reactor, build with
`-DNATIVEAPI_WASI_WEB` and export `nativeapi_message_dialog_attach`,
`nativeapi_message_dialog_detach`, and `nativeapi_message_dialog_complete`. Load
[message-dialog-host.js](../web/message-dialog-host.js):

```js
import { createMessageDialogHost } from './message-dialog-host.js';

const messageDialogHost = createMessageDialogHost();
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_message_dialog: messageDialogHost.imports,
});
wasi.initialize(instance);
messageDialogHost.attach(instance);
```

- Plain WASI commands keep `MessageDialog::IsExtendedSupported() == false` and
  `MessageDialog::Open() == false`.
- When attached, `message-dialog-host.js` prefers a modal HTML `<dialog>` element
  (supporting 1–3 buttons, Escape dismissal, and programmatic `Close()`), falling
  back to `window.confirm` / `window.alert` when DOM `<dialog>` is unavailable.

## Browser URL opener (opt-in)

To open external links from a WASI reactor, build with `-DNATIVEAPI_WASI_WEB`
and export `nativeapi_url_opener_attach` and `nativeapi_url_opener_detach`. Load
[url-opener-host.js](../web/url-opener-host.js):

```js
import { createUrlOpenerHost } from './url-opener-host.js';

const urlOpenerHost = createUrlOpenerHost();
const instance = await WebAssembly.instantiate(module, {
  wasi_snapshot_preview1: wasi.wasiImport,
  nativeapi_url_opener: urlOpenerHost.imports,
});
wasi.initialize(instance);
urlOpenerHost.attach(instance);
```

- Plain WASI commands keep `UrlOpener::IsSupported() == false` and report
  `UrlOpenErrorCode::kUnsupportedPlatform`.
- When attached, `UrlOpener` allows web-safe schemes (`http:`, `https:`, `mailto:`,
  `tel:`, `sms:`) and rejects unsafe schemes (`javascript:`, `data:`, `file:`, etc.)
  with `UrlOpenErrorCode::kInvalidUrlUnsupportedScheme`. `Open()` and `OpenAsync()`
  invoke `window.open(..., '_blank', 'noopener,noreferrer')` or a synthetic anchor
  click synchronously inside the user-gesture stack.

## Default runtime behavior

- `DeviceInfo::GetOsName()` reports `"WASI"`, and `GetArchitecture()` reports
  `"wasm32"` (or `"wasm64"`). App metadata is empty.
- Window/display enumeration returns empty; window wrappers expose no native
  handle and an invalid ID. Native window operations do nothing or return
  `false`.
- Native views, trays, global shortcuts, keyboard monitoring, drag and drop,
  file/message dialogs, notifications, launch-at-login, URL opening, screen
  capture/recording and accessibility integration are unavailable. Support
  queries return `false`.
- Preferences and secure storage do not persist data. Mutations return `false`,
  reads return the caller's default, and secure storage reports unavailable.
- Clipboard reads complete with failure and an empty payload. Writes and
  monitoring return `false`.
- `Application::Run()` returns `0` immediately, `IsRunning()` is `false`, and
  `Quit()` never terminates the WASI host. `IsMainThread()` always returns
  `true` in single-threaded builds; embedders needing queued dispatch can
  install `SetMainThreadDispatcher()`.
