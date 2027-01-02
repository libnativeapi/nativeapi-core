#!/usr/bin/env python3
"""Binary size measurement, exclusion verification, and PR report generator for nativeapi-core.

Subcommands:
  measure   Build one platform across configured include/exclude profiles, collect
            static library + per-module object breakdown + linked/stripped/gzip sizes,
            run exclusion/shrinkage assertions, and write a JSON report.
  report    Merge one or more platform measurement JSONs (optionally comparing head
            against base), render a Markdown report (and optional JSON summary), and
            optionally fail on assertion errors.
"""

from __future__ import annotations

import argparse
import gzip
import json
import os
import platform as py_platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any


# ---------------------------------------------------------------------------
# Profile & Platform Definitions
# ---------------------------------------------------------------------------

VIEW_EXT_MODULES = (
    "scroll_view",
    "virtual_list",
    "canvas_view",
)

CAPTURE_MODULES = (
    "screen_capture",
    "screen_capture_common",
    "screen_capturer",
    "screen_recorder",
    "capture_source",
    "audio_capturer",
)

HEAVY_OPTIONAL_MODULES = VIEW_EXT_MODULES + CAPTURE_MODULES


@dataclass(frozen=True)
class ProfileSpec:
    name: str
    label: str
    category: str  # "default" | "include" | "exclude" | "combined"
    include_modules: tuple[str, ...] = ()
    exclude_modules: tuple[str, ...] = ()
    expect_smaller_than: tuple[str, ...] = ()
    forbid_modules: tuple[str, ...] = ()


PROFILES: dict[str, ProfileSpec] = {
    "default": ProfileSpec(
        name="default",
        label="Default (Full)",
        category="default",
    ),
    "include_minimal": ProfileSpec(
        name="include_minimal",
        label="Include: url_opener (Minimal)",
        category="include",
        include_modules=("url_opener",),
        expect_smaller_than=("default",),
        forbid_modules=("canvas_view", "virtual_list", "screen_recorder", "screen_capturer"),
    ),
    "include_display": ProfileSpec(
        name="include_display",
        label="Include: display_manager",
        category="include",
        include_modules=("display_manager",),
        expect_smaller_than=("default",),
        forbid_modules=("canvas_view", "virtual_list", "tray_icon", "file_dialog"),
    ),
    "include_keyboard": ProfileSpec(
        name="include_keyboard",
        label="Include: keyboard_monitor",
        category="include",
        include_modules=("keyboard_monitor",),
        expect_smaller_than=("default",),
        forbid_modules=("canvas_view", "virtual_list", "screen_recorder", "tray_icon"),
    ),
    "include_window": ProfileSpec(
        name="include_window",
        label="Include: window + canvas_view",
        category="include",
        include_modules=("window", "canvas_view"),
        forbid_modules=("tray_icon", "file_dialog"),
    ),
    "include_window_lite": ProfileSpec(
        name="include_window_lite",
        label="Include: window (Exclude view_ext + capture)",
        category="combined",
        include_modules=("window",),
        exclude_modules=HEAVY_OPTIONAL_MODULES,
        expect_smaller_than=("default", "include_window"),
        forbid_modules=HEAVY_OPTIONAL_MODULES + ("tray_icon",),
    ),
    "exclude_view_ext": ProfileSpec(
        name="exclude_view_ext",
        label="Exclude: scroll_view + virtual_list + canvas_view",
        category="exclude",
        exclude_modules=VIEW_EXT_MODULES,
        expect_smaller_than=("default",),
        forbid_modules=VIEW_EXT_MODULES,
    ),
    "exclude_capture": ProfileSpec(
        name="exclude_capture",
        label="Exclude: screen/audio capture",
        category="exclude",
        exclude_modules=CAPTURE_MODULES,
        expect_smaller_than=("default",),
        forbid_modules=CAPTURE_MODULES,
    ),
    "exclude_view_and_capture": ProfileSpec(
        name="exclude_view_and_capture",
        label="Exclude: view_ext + capture",
        category="exclude",
        exclude_modules=HEAVY_OPTIONAL_MODULES,
        expect_smaller_than=("default",),
        forbid_modules=HEAVY_OPTIONAL_MODULES,
    ),
}

PRIMARY_PROFILE_SET = (
    "default",
    "include_minimal",
    "include_display",
    "include_keyboard",
    "include_window",
    "include_window_lite",
    "exclude_view_ext",
    "exclude_capture",
    "exclude_view_and_capture",
)

COMPACT_PROFILE_SET = (
    "default",
    "include_minimal",
    "include_display",
    "exclude_view_ext",
    "exclude_capture",
    "exclude_view_and_capture",
)

WINUI3_PROFILE_SET = (
    "default",
    "exclude_view_ext",
    "exclude_capture",
    "exclude_view_and_capture",
)


@dataclass(frozen=True)
class PlatformSpec:
    id: str
    display_name: str
    module_platform: str  # key in core/src/modules.json
    artifact_kind: str  # "elf_so" | "macho_dylib" | "pe_dll" | "wasm"
    default_profiles: tuple[str, ...]
    variant_group: str | None = None
    variant_label: str | None = None


PLATFORMS: dict[str, PlatformSpec] = {
    "linux-gtk4": PlatformSpec(
        id="linux-gtk4",
        display_name="Linux (GTK4)",
        module_platform="linux",
        artifact_kind="elf_so",
        default_profiles=PRIMARY_PROFILE_SET,
        variant_group="linux-gtk",
        variant_label="GTK4 (Default)",
    ),
    "linux-gtk3": PlatformSpec(
        id="linux-gtk3",
        display_name="Linux (GTK3)",
        module_platform="linux",
        artifact_kind="elf_so",
        default_profiles=COMPACT_PROFILE_SET,
        variant_group="linux-gtk",
        variant_label="GTK3",
    ),
    "macos": PlatformSpec(
        id="macos",
        display_name="macOS",
        module_platform="macos",
        artifact_kind="macho_dylib",
        default_profiles=COMPACT_PROFILE_SET,
    ),
    "windows": PlatformSpec(
        id="windows",
        display_name="Windows (Win32)",
        module_platform="windows",
        artifact_kind="pe_dll",
        default_profiles=PRIMARY_PROFILE_SET,
        variant_group="windows-ui",
        variant_label="Win32 (Default)",
    ),
    "windows-winui3": PlatformSpec(
        id="windows-winui3",
        display_name="Windows (WinUI 3)",
        module_platform="windows",
        artifact_kind="pe_dll",
        default_profiles=WINUI3_PROFILE_SET,
        variant_group="windows-ui",
        variant_label="WinUI 3",
    ),
    "android-arm64": PlatformSpec(
        id="android-arm64",
        display_name="Android (arm64-v8a)",
        module_platform="android",
        artifact_kind="elf_so",
        default_profiles=COMPACT_PROFILE_SET,
    ),
    "ios-device": PlatformSpec(
        id="ios-device",
        display_name="iOS (arm64)",
        module_platform="ios",
        artifact_kind="macho_dylib",
        default_profiles=COMPACT_PROFILE_SET,
    ),
    "ohos": PlatformSpec(
        id="ohos",
        display_name="OpenHarmony",
        module_platform="ohos",
        artifact_kind="elf_so",
        default_profiles=WINUI3_PROFILE_SET,
    ),
    "wasi": PlatformSpec(
        id="wasi",
        display_name="WASI (wasm32)",
        module_platform="wasi",
        artifact_kind="wasm",
        default_profiles=COMPACT_PROFILE_SET,
    ),
}

EXPORTS_MAP_CONTENT = """{
  global:
    JNI_OnLoad;
    native_*;
    free_c_*;
    cnativeapi_*;
    nativeapi_*;
    Java_*;
  local:
    *;
};
"""


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def log(msg: str) -> None:
    print(f"[size-check] {msg}", flush=True)


def run_cmd(
    cmd: list[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
    capture: bool = False,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    log(f"$ {' '.join(str(c) for c in cmd)}")
    return subprocess.run(
        [str(c) for c in cmd],
        cwd=str(cwd) if cwd else None,
        env=env,
        text=True,
        capture_output=capture,
        check=check,
    )


def gzip_size(path: Path) -> int:
    data = path.read_bytes()
    return len(gzip.compress(data, compresslevel=9, mtime=0))


def format_bytes(num: int | float | None) -> str:
    if num is None:
        return "—"
    sign = "-" if num < 0 else ""
    v = abs(float(num))
    if v < 1024:
        return f"{sign}{int(round(v))} B"
    if v < 1024 * 1024:
        return f"{sign}{v / 1024:.1f} KB"
    return f"{sign}{v / (1024 * 1024):.2f} MB"


def format_delta(
    base_val: int | None,
    head_val: int | None,
    *,
    warn_pct: float = 5.0,
    warn_bytes: int = 50 * 1024,
) -> tuple[str, str]:
    """Returns (formatted_delta, status_icon)."""
    if head_val is None:
        return "—", "➖"
    if base_val is None:
        return "new", "🆕"
    diff = head_val - base_val
    pct = (diff / base_val * 100.0) if base_val > 0 else (100.0 if diff > 0 else 0.0)
    sign = "+" if diff > 0 else ""
    text = f"{sign}{format_bytes(diff)} ({sign}{pct:.2f}%)"
    if diff == 0:
        return "0 B (0.00%)", "✅"
    if diff > 0 and (pct >= warn_pct or diff >= warn_bytes):
        return f"**{text}**", "⚠️"
    if diff < 0 and (abs(pct) >= 1.0 or abs(diff) >= 10 * 1024):
        return text, "📉"
    return text, "✅"


def format_savings(default_val: int | None, filtered_val: int | None) -> str:
    if not default_val or filtered_val is None:
        return "—"
    diff = filtered_val - default_val
    pct = diff / default_val * 100.0
    sign = "+" if diff > 0 else ""
    return f"{sign}{format_bytes(diff)} ({sign}{pct:.1f}%)"


def source_stem_from_object(obj_path: Path, platform_name: str) -> str:
    """Mirror core/cmake/ModuleFilter.cmake's _nativeapi_source_stem for .o/.obj files."""
    name = obj_path.name
    for ext in (".obj", ".o"):
        if name.endswith(ext):
            name = name[: -len(ext)]
            break
    for ext in (".cpp", ".mm", ".cc", ".cxx", ".c"):
        if name.endswith(ext):
            name = name[: -len(ext)]
            break

    norm = obj_path.as_posix()
    if "/capi/" in norm and name.endswith("_c"):
        return name[:-2]
    if name.endswith("_c"):
        return name[:-2]

    suffix = f"_{platform_name}"
    if name.endswith(suffix):
        base = name[: -len(suffix)]
        if base.endswith("_winui3"):
            base = base[: -len("_winui3")]
        return base

    return name


def extract_capi_symbols_for_module(core_dir: Path, stem: str) -> set[str]:
    """Parse exported native_* C API function declarations from core/src/capi/<stem>_c.h."""
    header = core_dir / "src" / "capi" / f"{stem}_c.h"
    if not header.exists():
        return set()
    text = header.read_text(encoding="utf-8", errors="replace")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    matches = re.findall(r"\b(native_[a-z0-9_]+)\s*\(", text)
    return set(matches)


def find_vs_tool(tool_name: str) -> str | None:
    """Locate MSVC tools like dumpbin.exe / lib.exe via PATH or vswhere."""
    found = shutil.which(tool_name)
    if found:
        return found
    if os.name != "nt":
        return None
    vswhere = Path(
        os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    ) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if not vswhere.exists():
        return None
    try:
        res = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ],
            capture_output=True,
            text=True,
            check=True,
        )
        vs_path = Path(res.stdout.strip())
        if not vs_path.exists():
            return None
        candidates = sorted(
            vs_path.glob(f"VC/Tools/MSVC/*/bin/Hostx64/x64/{tool_name}"),
            reverse=True,
        )
        if candidates:
            return str(candidates[0])
    except Exception:
        return None
    return None


def find_toolchain_tool(platform_id: str, names: list[str]) -> str | None:
    """Find strip/nm tool suitable for host or cross-compilation SDK."""
    search_dirs: list[Path] = []
    if platform_id == "android-arm64":
        ndk = os.environ.get("ANDROID_NDK_ROOT") or os.environ.get("ANDROID_NDK_HOME")
        if ndk:
            search_dirs.extend(Path(ndk).glob("toolchains/llvm/prebuilt/*/bin"))
    elif platform_id == "ohos":
        ohos_sdk = os.environ.get("OHOS_SDK_PATH") or os.environ.get("OHOS_NDK_HOME")
        if ohos_sdk:
            search_dirs.extend(Path(ohos_sdk).glob("**/llvm/bin"))
    elif platform_id == "wasi":
        wasi_sdk = os.environ.get("WASI_SDK_PATH")
        if wasi_sdk:
            search_dirs.append(Path(wasi_sdk) / "bin")

    for d in search_dirs:
        for name in names:
            cand = d / name
            if cand.exists() and os.access(cand, os.X_OK):
                return str(cand)
            cand_exe = d / f"{name}.exe"
            if cand_exe.exists():
                return str(cand_exe)

    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


def strip_binary(platform_id: str, artifact_kind: str, binary_path: Path) -> Path:
    """Create a stripped copy of the final artifact and return its path."""
    stripped = binary_path.with_name(binary_path.stem + ".stripped" + binary_path.suffix)
    shutil.copy2(binary_path, stripped)

    if artifact_kind == "pe_dll":
        return stripped

    if artifact_kind == "macho_dylib":
        strip_bin = find_toolchain_tool(platform_id, ["strip"])
        if strip_bin:
            run_cmd([strip_bin, "-x", str(stripped)], capture=True)
        return stripped

    if artifact_kind == "wasm":
        strip_bin = find_toolchain_tool(platform_id, ["llvm-strip", "wasm-strip"])
        if strip_bin:
            if Path(strip_bin).name.startswith("wasm-strip"):
                run_cmd([strip_bin, str(stripped)], capture=True)
            else:
                run_cmd([strip_bin, "--strip-all", str(stripped)], capture=True)
        return stripped

    strip_bin = find_toolchain_tool(platform_id, ["llvm-strip", "strip"])
    if strip_bin:
        run_cmd([strip_bin, "--strip-all", str(stripped)], capture=True)
    return stripped


def list_exported_symbols(
    platform_id: str, artifact_kind: str, binary_path: Path
) -> tuple[set[str], str]:
    """Return (exported_symbol_names, tool_used)."""
    symbols: set[str] = set()
    if artifact_kind == "pe_dll":
        dumpbin = find_vs_tool("dumpbin.exe")
        if dumpbin:
            res = run_cmd([dumpbin, "/EXPORTS", str(binary_path)], capture=True, check=False)
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    m = re.search(r"\b(native_[a-z0-9_]+|free_c_[a-z0-9_]+)\b", line)
                    if m:
                        symbols.add(m.group(1))
                return symbols, "dumpbin /EXPORTS"
        data = binary_path.read_bytes()
        for m in re.finditer(rb"(native_[a-z0-9_]+)", data):
            symbols.add(m.group(1).decode("ascii", errors="ignore"))
        return symbols, "binary-scan"

    if artifact_kind == "macho_dylib":
        nm = find_toolchain_tool(platform_id, ["nm"])
        if nm:
            res = run_cmd([nm, "-gU", str(binary_path)], capture=True, check=False)
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    parts = line.split()
                    if parts:
                        sym = parts[-1].lstrip("_")
                        if sym.startswith(("native_", "free_c_")):
                            symbols.add(sym)
                return symbols, "nm -gU"

    if artifact_kind == "wasm":
        nm = find_toolchain_tool(platform_id, ["llvm-nm", "nm"])
        if nm:
            res = run_cmd([nm, "--defined-only", str(binary_path)], capture=True, check=False)
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    parts = line.split()
                    if parts:
                        sym = parts[-1].lstrip("_")
                        if sym.startswith(("native_", "free_c_")):
                            symbols.add(sym)
                return symbols, f"{Path(nm).name} --defined-only"

    nm = find_toolchain_tool(platform_id, ["llvm-nm", "nm"])
    if nm:
        res = run_cmd([nm, "-D", "--defined-only", str(binary_path)], capture=True, check=False)
        if res.returncode == 0:
            for line in res.stdout.splitlines():
                parts = line.split()
                if parts:
                    sym = parts[-1]
                    if sym.startswith(("native_", "free_c_")):
                        symbols.add(sym)
            return symbols, f"{Path(nm).name} -D --defined-only"

    return symbols, "unavailable"


# ---------------------------------------------------------------------------
# CMake Wrapper Generation & Build
# ---------------------------------------------------------------------------

def generate_wrapper_project(
    wrapper_dir: Path,
    core_dir: Path,
    plat: PlatformSpec,
    profile: ProfileSpec,
) -> None:
    wrapper_dir.mkdir(parents=True, exist_ok=True)
    core_src = (core_dir / "src").resolve().as_posix()

    stub_c = wrapper_dir / "probe_stub.c"
    if plat.artifact_kind == "wasm":
        stub_c.write_text("int main(void) { return 0; }\n", encoding="utf-8")
    else:
        stub_c.write_text("void _nativeapi_size_probe_anchor(void) {}\n", encoding="utf-8")

    exports_map = wrapper_dir / "exports.map"
    exports_map.write_text(EXPORTS_MAP_CONTENT, encoding="utf-8")

    include_str = ";".join(profile.include_modules)
    exclude_str = ";".join(profile.exclude_modules)

    lines = [
        "cmake_minimum_required(VERSION 3.19)",
        "project(nativeapi_size_probe VERSION 0.0.1 LANGUAGES CXX C)",
    ]
    if plat.id == "windows-winui3":
        lines.append("set(CMAKE_CXX_STANDARD 20)")
        lines.append("set(CMAKE_CXX_STANDARD_REQUIRED ON)")
    else:
        lines.append("set(CMAKE_CXX_STANDARD 17)")
        lines.append("set(CMAKE_CXX_STANDARD_REQUIRED ON)")

    if include_str:
        lines.append(f'set(NATIVEAPI_INCLUDE_MODULES "{include_str}" CACHE STRING "" FORCE)')
    if exclude_str:
        lines.append(f'set(NATIVEAPI_EXCLUDE_MODULES "{exclude_str}" CACHE STRING "" FORCE)')

    if plat.id == "linux-gtk3":
        lines.append('set(NATIVEAPI_LINUX_BACKEND "GTK3" CACHE STRING "" FORCE)')
    elif plat.id == "linux-gtk4":
        lines.append('set(NATIVEAPI_LINUX_BACKEND "GTK4" CACHE STRING "" FORCE)')
    elif plat.id == "windows-winui3":
        lines.append('set(NATIVEAPI_ENABLE_WINUI3 ON CACHE BOOL "" FORCE)')

    lines.append(f'add_subdirectory("{core_src}" core_src)')

    if plat.artifact_kind in ("elf_so", "macho_dylib", "wasm"):
        lines.extend([
            "set_target_properties(nativeapi PROPERTIES POSITION_INDEPENDENT_CODE ON)",
            "target_compile_options(nativeapi PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden -fvisibility-inlines-hidden)",
        ])
    elif plat.artifact_kind == "pe_dll":
        if plat.id == "windows-winui3":
            lines.append("target_compile_features(nativeapi PUBLIC cxx_std_20)")
            lines.append("target_compile_options(nativeapi PRIVATE /utf-8 /bigobj /MP)")
        else:
            lines.append("target_compile_options(nativeapi PRIVATE /utf-8 /MP)")

    if plat.artifact_kind == "elf_so":
        # Pass $<TARGET_OBJECTS:nativeapi> directly on the link line so GNU ld (Linux)
        # and lld (Android/OHOS) both treat default-visibility C API functions as GC roots
        # under -Wl,--gc-sections while still inheriting PUBLIC platform link libraries.
        lines.extend([
            "add_library(nativeapi_probe SHARED probe_stub.c $<TARGET_OBJECTS:nativeapi>)",
            "target_link_libraries(nativeapi_probe PRIVATE nativeapi)",
            f'target_link_options(nativeapi_probe PRIVATE -Wl,--gc-sections -Wl,--exclude-libs,ALL "-Wl,--version-script={exports_map.as_posix()}")',
        ])
    elif plat.artifact_kind == "macho_dylib":
        lines.extend([
            "add_library(nativeapi_probe SHARED probe_stub.c)",
            'target_link_libraries(nativeapi_probe PRIVATE "-Wl,-force_load,$<TARGET_FILE:nativeapi>" nativeapi)',
            "target_link_options(nativeapi_probe PRIVATE -Wl,-dead_strip)",
            'set_target_properties(nativeapi_probe PROPERTIES MACOSX_RPATH ON INSTALL_NAME_DIR "@rpath")',
        ])
    elif plat.artifact_kind == "pe_dll":
        lines.extend([
            "add_library(nativeapi_probe SHARED probe_stub.c)",
            "target_link_libraries(nativeapi_probe PRIVATE nativeapi)",
            'target_link_options(nativeapi_probe PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:nativeapi>" /OPT:REF /OPT:ICF)',
        ])
    elif plat.artifact_kind == "wasm":
        lines.extend([
            "add_executable(nativeapi_probe probe_stub.c)",
            "target_link_libraries(nativeapi_probe PRIVATE -Wl,--whole-archive nativeapi -Wl,--no-whole-archive)",
            "target_link_options(nativeapi_probe PRIVATE -Wl,--gc-sections -Wl,--export-dynamic)",
        ])

    (wrapper_dir / "CMakeLists.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


def build_cmake_configure_args(
    plat: PlatformSpec,
    wrapper_dir: Path,
    build_dir: Path,
    *,
    winui3_packages_dir: Path | None = None,
    generator: str | None = None,
) -> list[str]:
    cmd = ["cmake", "-S", str(wrapper_dir), "-B", str(build_dir), "-DCMAKE_BUILD_TYPE=Release"]

    if generator:
        cmd.extend(["-G", generator])
    elif plat.id in ("linux-gtk4", "linux-gtk3", "macos", "ios-device", "android-arm64", "ohos", "wasi") and shutil.which("ninja"):
        cmd.extend(["-G", "Ninja"])

    if not os.environ.get("CMAKE_CXX_COMPILER_LAUNCHER"):
        for launcher in ("sccache", "ccache"):
            found = shutil.which(launcher)
            if found:
                cmd.append(f"-DCMAKE_CXX_COMPILER_LAUNCHER={found}")
                cmd.append(f"-DCMAKE_C_COMPILER_LAUNCHER={found}")
                cmd.append(f"-DCMAKE_OBJCXX_COMPILER_LAUNCHER={found}")
                cmd.append(f"-DCMAKE_OBJC_COMPILER_LAUNCHER={found}")
                break

    if plat.id == "android-arm64":
        ndk = os.environ.get("ANDROID_NDK_ROOT") or os.environ.get("ANDROID_NDK_HOME")
        if not ndk:
            raise RuntimeError("ANDROID_NDK_ROOT or ANDROID_NDK_HOME must be set for android-arm64")
        cmd.extend([
            "-DCMAKE_SYSTEM_NAME=Android",
            f"-DCMAKE_ANDROID_NDK={ndk}",
            "-DCMAKE_ANDROID_ARCH_ABI=arm64-v8a",
        ])
    elif plat.id == "ios-device":
        cmd.extend([
            "-DCMAKE_SYSTEM_NAME=iOS",
            "-DCMAKE_SYSTEM_VERSION=14.0",
            "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "-DCMAKE_OSX_SYSROOT=iphoneos",
            "-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO",
        ])
    elif plat.id == "ohos":
        toolchain = os.environ.get("OHOS_NATIVE_TOOLCHAIN")
        if not toolchain:
            raise RuntimeError("OHOS_NATIVE_TOOLCHAIN must be set for ohos")
        cmd.extend([
            "-DCMAKE_SYSTEM_NAME=OHOS",
            f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        ])
    elif plat.id == "wasi":
        wasi_sdk = os.environ.get("WASI_SDK_PATH")
        if not wasi_sdk:
            raise RuntimeError("WASI_SDK_PATH must be set for wasi")
        cmd.extend([
            f"-DCMAKE_TOOLCHAIN_FILE={Path(wasi_sdk) / 'share/cmake/wasi-sdk.cmake'}",
            "-DCMAKE_SYSTEM_NAME=WASI",
        ])
    elif plat.id == "windows-winui3":
        if not winui3_packages_dir:
            raise RuntimeError("--winui3-packages-dir is required for windows-winui3")
        pkgs = winui3_packages_dir.resolve()
        cmd.extend([
            "-DNATIVEAPI_ENABLE_WINUI3=ON",
            f"-DNATIVEAPI_WINAPPSDK_DIR={(pkgs / 'winappsdk').as_posix()}",
            f"-DNATIVEAPI_CPPWINRT_EXE={(pkgs / 'cppwinrt/bin/cppwinrt.exe').as_posix()}",
            f"-DNATIVEAPI_WEBVIEW2_DIR={(pkgs / 'webview2').as_posix()}",
        ])
    return cmd


def locate_artifact(build_dir: Path, candidates: list[str]) -> Path:
    for pattern in candidates:
        hits = sorted(build_dir.glob(pattern))
        for hit in hits:
            if hit.is_file():
                return hit
    raise FileNotFoundError(f"Could not find build artifact matching {candidates} in {build_dir}")


def collect_object_breakdown(build_dir: Path, module_platform: str) -> tuple[dict[str, dict[str, Any]], set[str]]:
    """Collect compiled .o/.obj files belonging to the `nativeapi` static library target."""
    modules: dict[str, dict[str, Any]] = {}
    stems_found: set[str] = set()

    obj_roots = [
        build_dir / "core_src" / "CMakeFiles" / "nativeapi.dir",
        build_dir / "core_src" / "nativeapi.dir" / "Release",
        build_dir / "core_src" / "nativeapi.dir",
    ]
    obj_files: list[Path] = []
    for root in obj_roots:
        if root.exists():
            obj_files.extend(p for p in root.rglob("*") if p.is_file() and p.suffix in (".o", ".obj"))
            if obj_files:
                break

    for obj in obj_files:
        stem = source_stem_from_object(obj, module_platform)
        stems_found.add(stem)
        size = obj.stat().st_size
        entry = modules.setdefault(stem, {"bytes": 0, "files": 0})
        entry["bytes"] += size
        entry["files"] += 1

    return modules, stems_found


def measure_profile(
    core_dir: Path,
    plat: PlatformSpec,
    profile: ProfileSpec,
    work_dir: Path,
    *,
    winui3_packages_dir: Path | None = None,
    generator: str | None = None,
    jobs: int | None = None,
) -> dict[str, Any]:
    t0 = time.monotonic()
    profile_dir = work_dir / f"{plat.id}_{profile.name}"
    wrapper_dir = profile_dir / "wrapper"
    build_dir = profile_dir / "build"
    if profile_dir.exists():
        shutil.rmtree(profile_dir)

    generate_wrapper_project(wrapper_dir, core_dir, plat, profile)

    cfg_cmd = build_cmake_configure_args(
        plat,
        wrapper_dir,
        build_dir,
        winui3_packages_dir=winui3_packages_dir,
        generator=generator,
    )
    run_cmd(cfg_cmd)

    build_cmd = ["cmake", "--build", str(build_dir), "--config", "Release"]
    parallel_jobs = jobs or os.cpu_count() or 4
    build_cmd.extend(["--parallel", str(parallel_jobs)])
    run_cmd(build_cmd)

    static_lib = locate_artifact(
        build_dir,
        [
            "core_src/libnativeapi.a",
            "core_src/Release/nativeapi.lib",
            "core_src/nativeapi.lib",
            "**/libnativeapi.a",
            "**/nativeapi.lib",
        ],
    )
    static_raw = static_lib.stat().st_size
    static_gz = gzip_size(static_lib)

    if plat.artifact_kind == "elf_so":
        probe_candidates = ["libnativeapi_probe.so", "Release/libnativeapi_probe.so", "**/libnativeapi_probe.so"]
    elif plat.artifact_kind == "macho_dylib":
        probe_candidates = ["libnativeapi_probe.dylib", "Release/libnativeapi_probe.dylib", "**/libnativeapi_probe.dylib"]
    elif plat.artifact_kind == "pe_dll":
        probe_candidates = ["Release/nativeapi_probe.dll", "nativeapi_probe.dll", "**/nativeapi_probe.dll"]
    else:
        probe_candidates = ["nativeapi_probe.wasm", "nativeapi_probe", "**/nativeapi_probe.wasm", "**/nativeapi_probe"]

    linked_bin = locate_artifact(build_dir, probe_candidates)
    linked_raw = linked_bin.stat().st_size
    stripped_bin = strip_binary(plat.id, plat.artifact_kind, linked_bin)
    linked_stripped = stripped_bin.stat().st_size
    linked_gzip = gzip_size(stripped_bin)

    modules_map, compiled_stems = collect_object_breakdown(build_dir, plat.module_platform)
    exported_syms, sym_tool = list_exported_symbols(plat.id, plat.artifact_kind, linked_bin)

    assertions: list[dict[str, Any]] = []
    if profile.forbid_modules:
        leaked_objs = sorted(m for m in profile.forbid_modules if m in compiled_stems)
        assertions.append({
            "name": f"{plat.id}/{profile.name}: excluded objects absent",
            "passed": len(leaked_objs) == 0,
            "detail": (
                f"Checked {len(profile.forbid_modules)} forbidden modules; 0 object files compiled."
                if not leaked_objs
                else f"Forbidden object files compiled: {', '.join(leaked_objs)}"
            ),
        })

        leaked_syms: list[str] = []
        checked_syms_total = 0
        for mod in profile.forbid_modules:
            mod_syms = extract_capi_symbols_for_module(core_dir, mod)
            checked_syms_total += len(mod_syms)
            hits = sorted(s for s in mod_syms if s in exported_syms)
            leaked_syms.extend(hits[:5])

        if sym_tool != "unavailable":
            assertions.append({
                "name": f"{plat.id}/{profile.name}: excluded C API symbols absent",
                "passed": len(leaked_syms) == 0,
                "detail": (
                    f"Verified via {sym_tool}: 0/{checked_syms_total} forbidden C API symbols exported."
                    if not leaked_syms
                    else f"Leaked symbols ({sym_tool}): {', '.join(leaked_syms[:10])}"
                ),
            })

    extra_artifacts: dict[str, int] = {}
    if plat.id == "windows-winui3" and winui3_packages_dir:
        bootstrap = (
            winui3_packages_dir
            / "winappsdk"
            / "runtimes"
            / "win-x64"
            / "native"
            / "Microsoft.WindowsAppRuntime.Bootstrap.dll"
        )
        if bootstrap.exists():
            extra_artifacts["winui3_bootstrap_dll_bytes"] = bootstrap.stat().st_size

    elapsed = round(time.monotonic() - t0, 1)
    result: dict[str, Any] = {
        "profile": profile.name,
        "label": profile.label,
        "category": profile.category,
        "include_modules": list(profile.include_modules),
        "exclude_modules": list(profile.exclude_modules),
        "static_lib": {
            "file": static_lib.name,
            "raw_bytes": static_raw,
            "gzip_bytes": static_gz,
            "object_files": sum(m["files"] for m in modules_map.values()),
            "module_count": len(modules_map),
        },
        "linked": {
            "file": linked_bin.name,
            "kind": plat.artifact_kind,
            "raw_bytes": linked_raw,
            "stripped_bytes": linked_stripped,
            "gzip_bytes": linked_gzip,
            "exported_capi_symbols": len(exported_syms),
            "symbol_tool": sym_tool,
        },
        "extra_artifacts": extra_artifacts,
        "assertions": assertions,
        "duration_sec": elapsed,
    }
    if profile.name == "default":
        result["modules"] = dict(
            sorted(modules_map.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
        )
    return result


def evaluate_cross_profile_assertions(
    plat: PlatformSpec, profile_results: dict[str, dict[str, Any]]
) -> list[dict[str, Any]]:
    """Verify filtered profiles actually reduce size compared to baseline profiles."""
    checks: list[dict[str, Any]] = []
    for name, data in profile_results.items():
        spec = PROFILES.get(name)
        if not spec or not spec.expect_smaller_than:
            continue
        cur_static = data["static_lib"]["raw_bytes"]
        cur_stripped = data["linked"]["stripped_bytes"]
        for ref_name in spec.expect_smaller_than:
            if ref_name not in profile_results:
                continue
            ref = profile_results[ref_name]
            ref_static = ref["static_lib"]["raw_bytes"]
            ref_stripped = ref["linked"]["stripped_bytes"]

            static_ok = cur_static < ref_static
            static_diff = ref_static - cur_static
            static_pct = (static_diff / ref_static * 100.0) if ref_static else 0.0
            checks.append({
                "name": f"{plat.id}/{name} < {ref_name} (static lib)",
                "passed": static_ok,
                "detail": (
                    f"{format_bytes(cur_static)} vs {format_bytes(ref_static)} "
                    f"(-{format_bytes(static_diff)}, -{static_pct:.1f}%)"
                ),
            })

            strict_linked = not (
                plat.id in ("wasi", "android-arm64", "ios-device", "ohos")
                and name in ("exclude_view_ext", "exclude_capture")
            )
            linked_ok = (cur_stripped < ref_stripped) if strict_linked else (cur_stripped <= ref_stripped)
            linked_diff = ref_stripped - cur_stripped
            linked_pct = (linked_diff / ref_stripped * 100.0) if ref_stripped else 0.0
            checks.append({
                "name": f"{plat.id}/{name} < {ref_name} (linked stripped)",
                "passed": linked_ok,
                "detail": (
                    f"{format_bytes(cur_stripped)} vs {format_bytes(ref_stripped)} "
                    f"(-{format_bytes(linked_diff)}, -{linked_pct:.1f}%)"
                ),
            })
    return checks


def cmd_measure(args: argparse.Namespace) -> int:
    core_dir = Path(args.core_dir).resolve()
    if not (core_dir / "src" / "CMakeLists.txt").exists():
        raise SystemExit(f"Invalid core directory: {core_dir} (src/CMakeLists.txt not found)")

    if args.platform not in PLATFORMS:
        raise SystemExit(f"Unknown platform '{args.platform}'. Valid: {', '.join(PLATFORMS)}")
    plat = PLATFORMS[args.platform]

    if args.profiles:
        profile_names = [p.strip() for p in args.profiles.split(",") if p.strip()]
    else:
        profile_names = list(plat.default_profiles)

    for p in profile_names:
        if p not in PROFILES:
            raise SystemExit(f"Unknown profile '{p}'. Valid: {', '.join(PROFILES)}")

    winui3_dir = Path(args.winui3_packages_dir).resolve() if args.winui3_packages_dir else None
    keep_build = args.keep_build
    work_dir = Path(args.build_dir).resolve() if args.build_dir else Path(tempfile.mkdtemp(prefix="nativeapi_size_"))

    try:
        profile_results: dict[str, dict[str, Any]] = {}
        all_assertions: list[dict[str, Any]] = []

        for pname in profile_names:
            log(f"=== Measuring {plat.display_name} [{pname}] ===")
            res = measure_profile(
                core_dir,
                plat,
                PROFILES[pname],
                work_dir,
                winui3_packages_dir=winui3_dir,
                generator=args.generator,
                jobs=args.jobs,
            )
            profile_results[pname] = res
            all_assertions.extend(res["assertions"])

        cross_checks = evaluate_cross_profile_assertions(plat, profile_results)
        all_assertions.extend(cross_checks)

        git_sha = ""
        try:
            git_sha = subprocess.check_output(
                ["git", "-C", str(core_dir), "rev-parse", "--short", "HEAD"],
                text=True,
            ).strip()
        except Exception:
            pass

        payload = {
            "schema_version": 1,
            "repo": "nativeapi-core",
            "git_sha": git_sha,
            "ref_label": args.ref_label or "",
            "host_os": py_platform.system(),
            "platform": {
                "id": plat.id,
                "display_name": plat.display_name,
                "module_platform": plat.module_platform,
                "artifact_kind": plat.artifact_kind,
                "variant_group": plat.variant_group,
                "variant_label": plat.variant_label,
            },
            "profiles": profile_results,
            "assertions": all_assertions,
        }

        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(payload, indent=2), encoding="utf-8")
        log(f"Wrote measurement report to {out_path}")

        failed = [a for a in all_assertions if not a["passed"]]
        if failed:
            log(f"ASSERTION FAILURES ({len(failed)}):")
            for f in failed:
                log(f"  FAIL: {f['name']} — {f['detail']}")
            if args.fail_on_assertion_error:
                return 1
        else:
            log(f"All {len(all_assertions)} assertions passed.")
        return 0
    finally:
        if not keep_build and not args.build_dir and work_dir.exists():
            shutil.rmtree(work_dir, ignore_errors=True)


# ---------------------------------------------------------------------------
# Report Generation (Merge + Diff Base vs Head + Markdown)
# ---------------------------------------------------------------------------

def load_measurements(paths: list[str]) -> dict[str, dict[str, Any]]:
    """Load measurement JSON files (or directories of JSONs) keyed by platform.id."""
    by_platform: dict[str, dict[str, Any]] = {}
    for raw in paths:
        p = Path(raw)
        files = sorted(p.rglob("*.json")) if p.is_dir() else ([p] if p.exists() else [])
        for f in files:
            try:
                data = json.loads(f.read_text(encoding="utf-8"))
            except Exception as exc:
                log(f"Skipping unreadable JSON {f}: {exc}")
                continue
            if isinstance(data, dict) and "platform" in data and "profiles" in data:
                by_platform[data["platform"]["id"]] = data
    return by_platform


def ordered_platform_ids(keys: set[str]) -> list[str]:
    order = list(PLATFORMS.keys())
    return sorted(keys, key=lambda k: order.index(k) if k in order else 999)


def render_markdown_report(
    head_map: dict[str, dict[str, Any]],
    base_map: dict[str, dict[str, Any]],
    *,
    marker: str = "<!-- nativeapi-core-size-report -->",
    title: str = "Binary Size Report (nativeapi-core)",
    warn_pct: float = 5.0,
    warn_kb: int = 50,
    head_ref: str = "",
    base_ref: str = "",
    max_comment_chars: int | None = None,
) -> tuple[str, dict[str, Any]]:
    warn_bytes = warn_kb * 1024
    plat_ids = ordered_platform_ids(set(head_map.keys()))

    warnings_list: list[str] = []
    all_assertions: list[dict[str, Any]] = []
    for pid in plat_ids:
        all_assertions.extend(head_map[pid].get("assertions", []))
    failed_assertions = [a for a in all_assertions if not a.get("passed", False)]

    for pid in plat_ids:
        h = head_map[pid]
        b = base_map.get(pid)
        pname_display = h["platform"]["display_name"]
        for prof_name, h_prof in h["profiles"].items():
            b_prof = b["profiles"].get(prof_name) if b else None
            if not b_prof:
                continue
            h_sz = h_prof["linked"]["stripped_bytes"]
            b_sz = b_prof["linked"]["stripped_bytes"]
            diff = h_sz - b_sz
            pct = (diff / b_sz * 100.0) if b_sz > 0 else 0.0
            if diff > 0 and (pct >= warn_pct or diff >= warn_bytes):
                warnings_list.append(
                    f"{pname_display} `{prof_name}`: +{format_bytes(diff)} (+{pct:.2f}%)"
                )

    lines: list[str] = [marker, f"## 📦 {title}", ""]

    meta_parts: list[str] = []
    if base_ref and head_ref:
        meta_parts.append(f"Comparing `{head_ref}` against `{base_ref}`")
    elif head_ref:
        meta_parts.append(f"Snapshot for `{head_ref}` (no base comparison)")
    meta_parts.append(f"Warning threshold: `> +{warn_pct:.1f}%` or `> +{warn_kb} KB` (non-blocking)")
    lines.append(" · ".join(meta_parts))
    lines.append("")

    if failed_assertions:
        lines.append(
            f"> ❌ **{len(failed_assertions)}/{len(all_assertions)} exclusion/filter assertions FAILED** — see details below."
        )
    elif all_assertions:
        lines.append(f"> ✅ All **{len(all_assertions)}** exclusion & filter assertions passed.")

    if warnings_list:
        lines.append(
            f"> ⚠️ **{len(warnings_list)}** target(s) exceeded size warning threshold (non-blocking): "
            + "; ".join(warnings_list[:5])
            + (" …" if len(warnings_list) > 5 else "")
        )
    elif base_map:
        lines.append("> 🟢 No binary size regressions above warning threshold.")
    lines.append("")

    lines.append("### Default Full Build Summary")
    lines.append("")
    if base_map:
        lines.append(
            "| Platform | Static Lib (PR / Δ) | Linked Stripped (Base → PR) | Δ Stripped | Gzip (PR / Δ) | Status |"
        )
        lines.append("| :--- | ---: | ---: | ---: | ---: | :---: |")
    else:
        lines.append(
            "| Platform | Static Lib | Linked Raw | Linked Stripped | Gzip | Modules |"
        )
        lines.append("| :--- | ---: | ---: | ---: | ---: | ---: |")

    for pid in plat_ids:
        h = head_map[pid]
        b = base_map.get(pid)
        h_def = h["profiles"].get("default")
        if not h_def:
            continue
        b_def = b["profiles"].get("default") if b else None
        p_label = h["platform"]["display_name"]
        h_static = h_def["static_lib"]["raw_bytes"]
        h_raw = h_def["linked"]["raw_bytes"]
        h_strip = h_def["linked"]["stripped_bytes"]
        h_gz = h_def["linked"]["gzip_bytes"]

        if base_map:
            b_static = b_def["static_lib"]["raw_bytes"] if b_def else None
            b_strip = b_def["linked"]["stripped_bytes"] if b_def else None
            b_gz = b_def["linked"]["gzip_bytes"] if b_def else None
            d_static, _ = format_delta(b_static, h_static, warn_pct=warn_pct, warn_bytes=warn_bytes)
            d_strip, icon = format_delta(b_strip, h_strip, warn_pct=warn_pct, warn_bytes=warn_bytes)
            d_gz, _ = format_delta(b_gz, h_gz, warn_pct=warn_pct, warn_bytes=warn_bytes)
            b_strip_s = format_bytes(b_strip) if b_strip is not None else "—"
            lines.append(
                f"| **{p_label}** | {format_bytes(h_static)} ({d_static}) "
                f"| {b_strip_s} → **{format_bytes(h_strip)}** | {d_strip} "
                f"| {format_bytes(h_gz)} ({d_gz}) | {icon} |"
            )
        else:
            lines.append(
                f"| **{p_label}** | {format_bytes(h_static)} | {format_bytes(h_raw)} "
                f"| **{format_bytes(h_strip)}** | {format_bytes(h_gz)} "
                f"| {h_def['static_lib']['module_count']} |"
            )
    lines.append("")

    variant_groups: dict[str, list[dict[str, Any]]] = {}
    for pid in plat_ids:
        vg = head_map[pid]["platform"].get("variant_group")
        if vg:
            variant_groups.setdefault(vg, []).append(head_map[pid])

    if any(len(v) >= 2 for v in variant_groups.values()):
        lines.append("### Platform Variant Comparison")
        lines.append("")
        lines.append("| Variant Group | Variant | Static Lib | Linked Stripped | Gzip | vs First Variant |")
        lines.append("| :--- | :--- | ---: | ---: | ---: | ---: |")
        for vg, items in variant_groups.items():
            if len(items) < 2:
                continue
            ref_def = items[0]["profiles"].get("default")
            ref_strip = ref_def["linked"]["stripped_bytes"] if ref_def else None
            for idx, item in enumerate(items):
                d = item["profiles"].get("default")
                if not d:
                    continue
                cur_strip = d["linked"]["stripped_bytes"]
                vs_ref = "baseline" if idx == 0 else format_savings(ref_strip, cur_strip)
                note = ""
                boot = d.get("extra_artifacts", {}).get("winui3_bootstrap_dll_bytes")
                if boot:
                    note = f" (+{format_bytes(boot)} Bootstrap DLL)"
                lines.append(
                    f"| `{vg}` | {item['platform'].get('variant_label') or item['platform']['display_name']} "
                    f"| {format_bytes(d['static_lib']['raw_bytes'])} "
                    f"| **{format_bytes(cur_strip)}**{note} "
                    f"| {format_bytes(d['linked']['gzip_bytes'])} | {vs_ref} |"
                )
        lines.append("")

    lines.append("<details>")
    lines.append("<summary><strong>📊 Include / Exclude Module Filtering Matrix (All Platforms)</strong></summary>")
    lines.append("")
    for pid in plat_ids:
        h = head_map[pid]
        b = base_map.get(pid)
        h_def = h["profiles"].get("default")
        def_strip = h_def["linked"]["stripped_bytes"] if h_def else None
        lines.append(f"#### {h['platform']['display_name']}")
        lines.append("")
        if base_map:
            lines.append("| Profile | Static Lib | Linked Stripped | Gzip | vs Default | Δ vs Base |")
            lines.append("| :--- | ---: | ---: | ---: | ---: | ---: |")
        else:
            lines.append("| Profile | Static Lib | Linked Stripped | Gzip | vs Default | Obj Files |")
            lines.append("| :--- | ---: | ---: | ---: | ---: | ---: |")
        for pname, pdata in h["profiles"].items():
            s_raw = pdata["static_lib"]["raw_bytes"]
            l_strip = pdata["linked"]["stripped_bytes"]
            l_gz = pdata["linked"]["gzip_bytes"]
            vs_def = "baseline" if pname == "default" else format_savings(def_strip, l_strip)
            if base_map:
                b_prof = b["profiles"].get(pname) if b else None
                b_strip = b_prof["linked"]["stripped_bytes"] if b_prof else None
                d_str, icon = format_delta(b_strip, l_strip, warn_pct=warn_pct, warn_bytes=warn_bytes)
                lines.append(
                    f"| `{pname}` ({pdata['label']}) | {format_bytes(s_raw)} | **{format_bytes(l_strip)}** "
                    f"| {format_bytes(l_gz)} | {vs_def} | {icon} {d_str} |"
                )
            else:
                lines.append(
                    f"| `{pname}` ({pdata['label']}) | {format_bytes(s_raw)} | **{format_bytes(l_strip)}** "
                    f"| {format_bytes(l_gz)} | {vs_def} | {pdata['static_lib']['object_files']} |"
                )
        lines.append("")
    lines.append("</details>")
    lines.append("")

    lines.append("<details>")
    lines.append("<summary><strong>🧩 Per-Module Compiled Object Breakdown (Top Modules & Share %)</strong></summary>")
    lines.append("")
    for pid in plat_ids:
        h = head_map[pid]
        b = base_map.get(pid)
        h_mods = h["profiles"].get("default", {}).get("modules", {})
        if not h_mods:
            continue
        b_mods = b["profiles"].get("default", {}).get("modules", {}) if b else {}
        total_bytes = sum(v["bytes"] for v in h_mods.values()) or 1
        sorted_mods = sorted(h_mods.items(), key=lambda kv: kv[1]["bytes"], reverse=True)
        top_n = 15

        lines.append(f"#### {h['platform']['display_name']} ({len(sorted_mods)} modules, total obj {format_bytes(total_bytes)})")
        lines.append("")
        if base_map:
            lines.append("| # | Module | Object Size | Share | Files | Δ vs Base |")
            lines.append("| ---: | :--- | ---: | ---: | ---: | ---: |")
        else:
            lines.append("| # | Module | Object Size | Share | Files |")
            lines.append("| ---: | :--- | ---: | ---: | ---: |")

        for idx, (mod_name, info) in enumerate(sorted_mods[:top_n], start=1):
            share = info["bytes"] / total_bytes * 100.0
            if base_map:
                b_bytes = b_mods.get(mod_name, {}).get("bytes")
                d_str, icon = format_delta(b_bytes, info["bytes"], warn_pct=10.0, warn_bytes=10 * 1024)
                lines.append(
                    f"| {idx} | `{mod_name}` | {format_bytes(info['bytes'])} | {share:.1f}% | {info['files']} | {icon} {d_str} |"
                )
            else:
                lines.append(
                    f"| {idx} | `{mod_name}` | {format_bytes(info['bytes'])} | {share:.1f}% | {info['files']} |"
                )
        if len(sorted_mods) > top_n:
            rest_bytes = sum(v["bytes"] for _, v in sorted_mods[top_n:])
            rest_share = rest_bytes / total_bytes * 100.0
            extra_col = " | — |" if base_map else " |"
            lines.append(
                f"| — | *Other {len(sorted_mods) - top_n} modules* | {format_bytes(rest_bytes)} | {rest_share:.1f}% | —{extra_col}"
            )
        lines.append("")
    lines.append("</details>")
    lines.append("")

    lines.append("<details>")
    lines.append(
        f"<summary><strong>🛡️ Exclusion & Filter Verification Assertions "
        f"({len(all_assertions) - len(failed_assertions)}/{len(all_assertions)} passed)</strong></summary>"
    )
    lines.append("")
    lines.append("| Status | Check | Details |")
    lines.append("| :---: | :--- | :--- |")
    for a in all_assertions:
        st = "✅" if a.get("passed") else "❌"
        lines.append(f"| {st} | `{a['name']}` | {a['detail']} |")
    lines.append("")
    lines.append("</details>")
    lines.append("")

    md = "\n".join(lines)
    if max_comment_chars and len(md) > max_comment_chars:
        suffix = (
            "\n\n---\n> ℹ️ *Report truncated to fit GitHub PR comment size limit. "
            "See the workflow Job Summary or uploaded `core-size-report` artifact for the complete breakdown.*\n"
        )
        cut = max_comment_chars - len(suffix)
        md = md[:cut].rsplit("\n", 1)[0] + suffix

    summary = {
        "platforms": plat_ids,
        "warnings_count": len(warnings_list),
        "warnings": warnings_list,
        "assertions_total": len(all_assertions),
        "assertions_failed": len(failed_assertions),
        "failed_assertions": failed_assertions,
    }
    return md, summary


def cmd_report(args: argparse.Namespace) -> int:
    head_map = load_measurements(args.head)
    if not head_map:
        raise SystemExit(f"No valid head measurement JSON files found in: {args.head}")
    base_map = load_measurements(args.base) if args.base else {}

    md_full, summary = render_markdown_report(
        head_map,
        base_map,
        marker=args.marker,
        title=args.title,
        warn_pct=args.warn_pct,
        warn_kb=args.warn_kb,
        head_ref=args.head_ref or "",
        base_ref=args.base_ref or "",
    )

    if args.markdown_out:
        p = Path(args.markdown_out)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(md_full, encoding="utf-8")
        log(f"Wrote full Markdown report to {p} ({len(md_full)} chars)")

    if args.comment_out:
        md_comment, _ = render_markdown_report(
            head_map,
            base_map,
            marker=args.marker,
            title=args.title,
            warn_pct=args.warn_pct,
            warn_kb=args.warn_kb,
            head_ref=args.head_ref or "",
            base_ref=args.base_ref or "",
            max_comment_chars=60000,
        )
        p = Path(args.comment_out)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(md_comment, encoding="utf-8")
        log(f"Wrote PR comment Markdown to {p} ({len(md_comment)} chars)")

    if args.summary_json:
        p = Path(args.summary_json)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(json.dumps(summary, indent=2), encoding="utf-8")

    if not args.markdown_out and not args.comment_out:
        print(md_full)

    if summary["assertions_failed"] > 0 and args.fail_on_assertion_error:
        log(f"Failing due to {summary['assertions_failed']} failed exclusion/filter assertion(s).")
        return 1
    return 0


# ---------------------------------------------------------------------------
# CLI Entrypoint
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="nativeapi-core binary size check tool")
    sub = parser.add_subparsers(dest="command", required=True)

    m = sub.add_parser("measure", help="Build and measure one platform across profiles")
    m.add_argument(
        "--core-dir",
        default=str(Path(__file__).resolve().parent.parent),
        help="Path to nativeapi-core root directory",
    )
    m.add_argument("--platform", required=True, choices=sorted(PLATFORMS.keys()))
    m.add_argument("--profiles", default="", help="Comma-separated profile names (defaults to platform preset)")
    m.add_argument("--output", required=True, help="Output JSON file path")
    m.add_argument("--ref-label", default="", help="Label for git ref (e.g. head / base)")
    m.add_argument("--build-dir", default="", help="Explicit build directory (preserved if set)")
    m.add_argument("--keep-build", action="store_true", help="Do not delete temporary build directory")
    m.add_argument("--winui3-packages-dir", default="", help="Restored WinUI3 NuGet packages directory")
    m.add_argument("--generator", default="", help="Override CMake generator")
    m.add_argument("--jobs", type=int, default=0, help="Parallel build jobs")
    m.add_argument(
        "--fail-on-assertion-error",
        action="store_true",
        help="Exit non-zero if any exclusion/shrinkage assertion fails",
    )
    m.set_defaults(func=cmd_measure)

    r = sub.add_parser("report", help="Merge measurement JSONs and generate Markdown diff report")
    r.add_argument("--head", nargs="+", required=True, help="Head measurement JSON file(s) or directory")
    r.add_argument("--base", nargs="*", default=[], help="Base measurement JSON file(s) or directory")
    r.add_argument("--markdown-out", default="", help="Output path for full Markdown report")
    r.add_argument("--comment-out", default="", help="Output path for PR-comment-safe Markdown (<=60k chars)")
    r.add_argument("--summary-json", default="", help="Output path for machine-readable summary JSON")
    r.add_argument("--marker", default="<!-- nativeapi-core-size-report -->")
    r.add_argument("--title", default="Binary Size Report (nativeapi-core)")
    r.add_argument("--head-ref", default="")
    r.add_argument("--base-ref", default="")
    r.add_argument("--warn-pct", type=float, default=5.0)
    r.add_argument("--warn-kb", type=int, default=50)
    r.add_argument(
        "--fail-on-assertion-error",
        action="store_true",
        help="Exit non-zero if any exclusion/filter assertion failed",
    )
    r.set_defaults(func=cmd_report)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
