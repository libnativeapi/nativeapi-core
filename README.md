# nativeapi

> **Issues:** Please report bugs and feature requests in [nativeapi issues](https://github.com/libnativeapi/nativeapi/issues). Include the package name, version, operating system, and a minimal reproduction.

A cross-platform C++ library providing unified access to native system APIs — windows, tray icons, menus, displays, keyboard, dialogs, storage and more. It also exposes a C ABI that the language bindings are generated from.

| Linux | macOS | Windows |
|:-----:|:-----:|:-------:|
| ✅ | ✅ | ✅ |

🚧 **Work in Progress**: this library is under active development.

Language bindings: [Flutter](https://github.com/libnativeapi/nativeapi) · [Rust](https://github.com/lijy91-archives-repos/nativeapi-rust) · [C#](https://github.com/libnativeapi/nativeapi-csharp)

## Installation

Requires CMake 3.10+ and a C++17 compiler. On Linux, install the GTK 4 headers (`sudo apt install libgtk-4-dev`; or `libgtk-3-dev` when configuring with `-DNATIVEAPI_LINUX_BACKEND=GTK3` — see [docs/linux-gtk.md](docs/linux-gtk.md)).

Add the repository to your project and link the `nativeapi` target:

```cmake
add_subdirectory(nativeapi)
target_link_libraries(your_app PRIVATE nativeapi)
```

On Windows, configure with `-DNATIVEAPI_ENABLE_WINUI3=ON` to use the WinUI 3 backends for menus, dialogs, title bars and notifications — see [docs/winui3.md](docs/winui3.md).

On Linux, window control policies depend on the window manager and decoration type — see [docs/linux-window-controls.md](docs/linux-window-controls.md) for supported behavior and compositor limitations.

Omarchy 4.5 can keep a banner visible after the notification service accepts a close request. When Quickshell serves notifications, `OMARCHY_PATH` is set and `omarchy-shell` is available, nativeapi appends an invisible random identifier to the D-Bus summary for each delivery. The identifier lets `Remove()` dismiss the matching banner without closing others with the same title. The identifier may appear in notification history or raw text copied from it. If the shell command fails, the banner may remain until it expires.

WebAssembly compilation of the C++ API and C ABI is supported with Emscripten.
This is a compile-only backend; native desktop services are unavailable. See
[docs/wasm.md](docs/wasm.md) for build commands, embedding and limitations.

### Filtering modules

Use `NATIVEAPI_INCLUDE_MODULES` and `NATIVEAPI_EXCLUDE_MODULES` (CMake cache variables or environment variables, comma- or semicolon-separated `core/src/` stems) to trim what gets compiled:

```bash
# Exclude specific modules or sub-features (e.g. Mac App Store builds)
cmake -S . -B build -DNATIVEAPI_EXCLUDE_MODULES="accessibility_manager,keyboard_monitor"

# Include only selected modules (transitive local #include dependencies are resolved automatically)
cmake -S . -B build -DNATIVEAPI_INCLUDE_MODULES="tray_icon,shortcut_manager"

# Combine both
cmake -S . -B build \
  -DNATIVEAPI_INCLUDE_MODULES="application,window,tray_icon,shortcut_manager" \
  -DNATIVEAPI_EXCLUDE_MODULES="keyboard_monitor"
```

Each excluded entry `<name>` omits matching source files and defines `NATIVEAPI_EXCLUDE_<UPPER_NAME>=1`.

## Quick Start

```cpp
#include <iostream>
#include "nativeapi.h"

using namespace nativeapi;

int main() {
  for (const auto& display : DisplayManager::GetInstance().GetAll()) {
    auto size = display->GetSize();
    std::cout << display->GetName() << ": " << size.width << "x" << size.height << "\n";
  }
}
```

## Examples

See [`examples/`](examples). Each directory is a standalone program for one module (C++ and C variants), built together with the library:

```bash
cmake -S . -B build
cmake --build build
./build/examples/display_example/display_example
```

## Contributing

Development happens in [nativeapi](https://github.com/libnativeapi/nativeapi), which holds every binding and the code generator and checks out the core library as a submodule:

```bash
git clone --recursive https://github.com/libnativeapi/nativeapi.git
```

Files marked `AUTO-GENERATED. DO NOT EDIT.` are generated from the C++ headers in [nativeapi-core](https://github.com/libnativeapi/nativeapi-core). To change the C++ API or platform implementations, open a pull request **only** in [nativeapi-core](https://github.com/libnativeapi/nativeapi-core) — maintainers will regenerate and sync the main repository after merge. Do **not** open pull requests in `libnativeapi/nativeapi` that only bump the `core` submodule pointer or update generated binding/reference files; only open a PR in the main repo if you modified hand-written (non-generated) code under `bindings/`, `tools/codegen/`, `specs/`, `examples/`, or `website/`.

Report all bugs and feature requests in [nativeapi issues](https://github.com/libnativeapi/nativeapi/issues). Include the affected package or binding, its version, your operating system, and a minimal reproduction.

## License

[MIT](./LICENSE)
