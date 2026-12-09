# WASI compilation

The WASI backend builds the complete C++ API and generated C ABI for
single-threaded WebAssembly System Interface (`wasm32-unknown-wasip1`, no
threads). Shared logic (geometry, layout, handle management,
events, positioning and validation) remains available, while native desktop
services explicitly report unsupported.

Because the output is a standard single-threaded WASI Preview 1 binary with no
SharedArrayBuffer or Emscripten glue, the same `.wasm` runs both in WASI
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

## Runtime behavior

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
