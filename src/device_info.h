#pragma once

#include <memory>
#include <string>
#include <vector>

namespace nativeapi {

/**
 * @brief Coarse physical form factor of the device.
 */
enum class DeviceFormFactor {
  /** Form factor cannot be determined. */
  Unknown,
  /** Desktop, laptop, or 2-in-1 workstation computer. */
  Desktop,
  /** Handheld smartphone. */
  Phone,
  /** Tablet computer. */
  Tablet,
  /** Foldable mobile device with a hinge or folding display. */
  Foldable,
  /** Wearable device such as a smartwatch. */
  Wearable,
  /** Television or set-top box. */
  Tv
};

/**
 * @brief Linux desktop environment or session style.
 *
 * Ubuntu and Omarchy represent distinct session styles built on top of GNOME
 * and Hyprland respectively. Non-Linux platforms always report Unknown.
 */
enum class DesktopEnvironment {
  /** Desktop environment is unavailable, unrecognized, or not applicable. */
  Unknown,
  /** GNOME desktop environment. */
  Gnome,
  /** KDE Plasma desktop environment. */
  Kde,
  /** Ubuntu GNOME session style (e.g. ubuntu:GNOME). */
  Ubuntu,
  /** Hyprland Wayland compositor session. */
  Hyprland,
  /** Omarchy session style (Hyprland-based). */
  Omarchy,
  /** Xfce desktop environment. */
  Xfce,
  /** Cinnamon desktop environment. */
  Cinnamon,
  /** MATE desktop environment. */
  Mate,
  /** LXQt desktop environment. */
  Lxqt,
  /** Unity desktop environment. */
  Unity
};

/**
 * @brief Read-only description of the machine the process runs on.
 *
 * DeviceInfo answers "what is this machine": its user-visible name, hardware
 * model, and operating system. It deliberately excludes dynamic resource
 * metrics (CPU load, memory) and any unique machine identifier. Values are
 * queried on every call, except immutable process/build architecture data.
 * A getter whose value the platform cannot provide returns an empty string.
 *
 * Typical usage:
 * @code
 * auto& info = nativeapi::DeviceInfo::GetInstance();
 * std::string model = info.GetModel();  // e.g. "MacBookPro18,1"
 * @endcode
 */
class DeviceInfo {
 public:
  /**
   * @brief Get the singleton instance of DeviceInfo.
   *
   * @return Reference to the singleton DeviceInfo instance
   */
  static DeviceInfo& GetInstance();

  /**
   * @brief Get the user-visible device name.
   *
   * @note Platform availability:
   * - macOS: the computer name, e.g. "Jerry's MacBook Pro"
   * - Windows: the computer's DNS host name
   * - Linux: the host name
   * - Android: Settings.Global.DEVICE_NAME when initialized, falling back to Build.MODEL
   * - iOS: the device name from UIDevice
   * - OHOS: the current user-assigned Settings device name when an initialized
   *   UI host/context is attached and the public SDK read succeeds. Before host
   *   attachment, or if that name is unavailable/empty, the product market name
   *   is returned instead. Workers marshal the Settings read to the host UI.
   *
   * @return The device name, or "" if unavailable.
   */
  std::string GetName() const;

  /**
   * @brief Get the hardware model identifier.
   *
   * - macOS / iOS: e.g. "MacBookPro18,1" / "iPhone15,2"
   * - Windows / Linux: the SMBIOS product name, e.g. "XPS 13 9310"
   * - Android: e.g. "Pixel 7 Pro"
   * - OHOS: the public deviceinfo product model, which can be "emulator".
   *
   * @return The model, or "" if unavailable.
   */
  std::string GetModel() const;

  /**
   * @brief Get the hardware manufacturer, e.g. "Apple", "Dell Inc.".
   *
   * @return The manufacturer, or "" if unavailable.
   */
  std::string GetManufacturer() const;

  /**
   * @brief Get the operating system name.
   *
   * E.g. "macOS", "Windows", "Ubuntu", "iOS", "Android", "OpenHarmony".
   * On Linux this is the distribution name from /etc/os-release.
   * On OHOS this is the SDK distribution name; an unavailable name stays empty
   * rather than being replaced with another operating system's name.
   *
   * @return The OS name, or "" if unavailable.
   */
  std::string GetOsName() const;

  /**
   * @brief Get the operating system version, e.g. "14.5" or "10.0.22631".
   *
   * On OHOS this is the SDK distribution version, falling back to the actual
   * SDK full OS name if the distribution version is unavailable.
   *
   * @return The OS version, or "" if unavailable.
   */
  std::string GetOsVersion() const;

  /**
   * @brief Get the operating system API level or major version number.
   *
   * @note Platform availability:
   * - macOS: ✅ Major OS version (e.g. 14, 15) from NSProcessInfo.operatingSystemVersion
   * - Windows: ✅ Major OS version (e.g. 10) from RtlGetVersion
   * - Linux: ⚠️ Parsed major number from /etc/os-release VERSION_ID (falling back to kernel major)
   * - Android: ✅ Android SDK_INT (e.g. 34, 35)
   * - iOS: ✅ Major iOS version (e.g. 17, 18) from NSProcessInfo.operatingSystemVersion
   * - OpenHarmony: ✅ SDK API version from OH_GetSdkApiVersion()
   *
   * @return The API level or major version number, or 0 if unavailable.
   */
  int GetOsApiLevel() const;

  /**
   * @brief Get the coarse physical form factor of this device.
   *
   * @note Platform availability:
   * - macOS: ✅ Always DeviceFormFactor::Desktop
   * - Windows: ✅ Always DeviceFormFactor::Desktop
   * - Linux: ✅ Always DeviceFormFactor::Desktop
   * - Android: ✅ Detects Wearable, Tv, Foldable (hinge sensor), Desktop, Tablet (sw>=600dp), Phone
   * - iOS: ✅ Maps UIDevice.userInterfaceIdiom to Phone, Tablet, Tv, or Desktop
   * - OpenHarmony: ✅ Maps OH_GetDeviceType() and foldable display state
   *
   * @return The detected DeviceFormFactor, or DeviceFormFactor::Unknown if unavailable.
   */
  DeviceFormFactor GetFormFactor() const;

  /**
   * @brief Get the active Linux desktop environment or session style.
   *
   * Reads standard Linux session environment variables (such as
   * XDG_CURRENT_DESKTOP, XDG_SESSION_DESKTOP, DESKTOP_SESSION, GDMSESSION,
   * OMARCHY_PATH, OMARCHY_STATE_DIR, HYPRLAND_INSTANCE_SIGNATURE, and
   * KDE_FULL_SESSION) and falls back to the OS name when no explicit session
   * is present.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns DesktopEnvironment::Unknown
   * - Windows: ❌ Not applicable - Always returns DesktopEnvironment::Unknown
   * - Linux: ✅ Fully supported - Resolves from session environment and OS name
   * - Android: ❌ Not applicable - Always returns DesktopEnvironment::Unknown
   * - iOS: ❌ Not applicable - Always returns DesktopEnvironment::Unknown
   * - OpenHarmony: ❌ Not applicable - Always returns DesktopEnvironment::Unknown
   *
   * @return The detected DesktopEnvironment, or DesktopEnvironment::Unknown if unavailable.
   */
  DesktopEnvironment GetDesktopEnvironment() const;

  /**
   * @brief Resolve a Linux desktop environment from a caller-supplied environment list.
   *
   * Pure, portable resolver that inspects the provided @c KEY=value entries and
   * @p os_name without reading the current process environment. Explicit
   * session variables take precedence over OS name fallbacks.
   *
   * @param environment List of environment entries in @c KEY=value format.
   * @param os_name Operating system or distribution name for fallback detection.
   * @return The resolved DesktopEnvironment, or DesktopEnvironment::Unknown if unrecognized.
   */
  DesktopEnvironment ResolveDesktopEnvironment(const std::vector<std::string>& environment,
                                               const std::string& os_name) const;

  /**
   * @brief Whether direct touch input detection is available on this host.
   * Returns false when the platform cannot report touchscreen capability.
   * @note Platform availability:
   * - macOS: Supported, reports no touchscreen.
   * - Windows: Uses the system touch contact count.
   * - Linux: Requires readable input device information in sysfs.
   * - Android: Requires an initialized application context.
   * - iOS: Supported for phones and tablets.
   * - OpenHarmony: Uses device form factor.
   * - WASI: Unsupported.
   */
  static bool IsTouchInputDetectionSupported();

  /**
   * @brief Whether the device has direct touch input, excluding trackpads.
   * Returns false when unavailable. See IsTouchInputDetectionSupported().
   */
  bool HasTouchInput() const;

  /**
   * @brief Get the kernel version.
   *
   * - macOS / iOS / Linux / Android / OHOS: the uname release, e.g. "23.5.0"
   * - Windows: same as GetOsVersion()
   *
   * @return The kernel version, or "" if unavailable.
   */
  std::string GetKernelVersion() const;

  /**
   * @brief Get the processor architecture of the running process.
   *
   * E.g. "arm64", "x86_64".
   *
   * @note Platform availability:
   * - macOS: uname machine; OS-reported architecture may reflect translation.
   * - Windows: native system architecture from GetNativeSystemInfo, which can
   *   differ from this process under compatibility/emulation.
   * - Linux: uname machine, which may differ from the process ABI.
   * - Android: uname machine, which may differ from the process ABI.
   * - iOS: compiler target architecture (arm64/x86_64); unknown targets return empty.
   * - OHOS: compiler target architecture (aarch64/x86_64/arm/i686), independent
   *   of the kernel's machine value or supported ABI list. Unknown targets
   *   return empty. This describes the running library's process ABI.
   *
   * @return The architecture, or "" if unavailable.
   */
  std::string GetArchitecture() const;

  // Prevent copying and moving
  DeviceInfo(const DeviceInfo&) = delete;
  DeviceInfo& operator=(const DeviceInfo&) = delete;
  DeviceInfo(DeviceInfo&&) = delete;
  DeviceInfo& operator=(DeviceInfo&&) = delete;

  class Impl {
   public:
    virtual ~Impl() = default;

    virtual std::string GetName() const = 0;
    virtual std::string GetModel() const = 0;
    virtual std::string GetManufacturer() const = 0;
    virtual std::string GetOsName() const = 0;
    virtual std::string GetOsVersion() const = 0;
    virtual int GetOsApiLevel() const = 0;
    virtual DeviceFormFactor GetFormFactor() const = 0;
    virtual DesktopEnvironment GetDesktopEnvironment() const {
      return DesktopEnvironment::Unknown;
    }
    virtual std::string GetKernelVersion() const = 0;
    virtual std::string GetArchitecture() const = 0;
  };

 private:
  DeviceInfo();
  ~DeviceInfo();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
