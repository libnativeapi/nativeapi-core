# Linux GTK Backends (GTK 4 & GTK 3)

`nativeapi-core` supports both **GTK 4** (default) and **GTK 3** on Linux.

GTK 4 aborts at runtime if GTK 3 symbols are loaded into the same process, while
embedders such as Flutter Linux still run on GTK 3. Supporting both backends at
build time lets standalone and GTK 4 apps use GTK 4 out of the box without
breaking GTK 3 hosts.

## CMake Configuration

Select the Linux backend with `NATIVEAPI_LINUX_BACKEND` (case-insensitive):

| Value | Default | `pkg-config` module | Compile definition |
| --- | --- | --- | --- |
| `GTK4` | Yes | `gtk4` | `NATIVEAPI_LINUX_GTK4` |
| `GTK3` | No | `gtk+-3.0` | `NATIVEAPI_LINUX_GTK3` |

```bash
# Default (GTK 4)
cmake -S . -B build
cmake --build build

# Explicit GTK 3 (e.g. for GTK 3 hosts such as Flutter Linux)
cmake -S . -B build-gtk3 -DNATIVEAPI_LINUX_BACKEND=GTK3
cmake --build build-gtk3
```

`NATIVEAPI_LINUX_GTK4` / `NATIVEAPI_LINUX_GTK3` is exported as a `PUBLIC`
compile definition on the `nativeapi` target. Public C++ (`src/*.h`) and C ABI
(`src/capi/*.h`) headers remain completely backend-agnostic.

## Source-Selection Contract for Downstream Bindings

All Linux platform sources live directly in `src/platform/linux/*.cpp` and
compile cleanly under **both** GTK 4 and GTK 3 — non-CMake build systems do not
need to maintain separate per-GTK file lists:

1. Compile every `src/platform/linux/*.cpp`.
2. Link against either `gtk4` (with `-DNATIVEAPI_LINUX_GTK4`) or `gtk+-3.0`
   (with `-DNATIVEAPI_LINUX_GTK3`), plus `x11`, `xi`, and `pthread`.
3. `src/platform/linux/gtk_compat_linux.h` validates that the compile definition
   matches `GTK_MAJOR_VERSION` from `<gtk/gtk.h>` and fails compilation if they
   disagree.

## Downstream Binding Defaults

- **C++, Rust, Swift, Go, Python, JS, C#**: follow core's default (**GTK 4**).
  - CMake-based bindings (Go, Python, JS, C#): pass `-DNATIVEAPI_LINUX_BACKEND=GTK3`
    to build against GTK 3.
  - Rust (`cnativeapi` / `nativeapi`): enable the `gtk3` Cargo feature or set
    `NATIVEAPI_LINUX_BACKEND=GTK3`.
  - Swift (`Package.swift`): set `NATIVEAPI_LINUX_BACKEND=GTK3` to use `CGTK3`
    instead of `CGTK4`.
- **Dart / Flutter (`cnativeapi` / `nativeapi_flutter`)**: defaults to **GTK 3**
  to match Flutter's Linux embedder. Opt into GTK 4 via
  `hooks.user_defines.cnativeapi.linux_backend: gtk4` in `pubspec.yaml` or
  `NATIVEAPI_LINUX_BACKEND=GTK4`.
