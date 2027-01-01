#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../src/device_info.h"

using nativeapi::DesktopEnvironment;
using nativeapi::DeviceInfo;

namespace {

int g_failures = 0;

void ExpectEq(DesktopEnvironment actual, DesktopEnvironment expected, const char* label) {
  if (actual != expected) {
    std::cerr << "FAIL [" << label << "]: expected " << static_cast<int>(expected) << ", got "
              << static_cast<int>(actual) << "\n";
    ++g_failures;
  }
}

void RunSyntheticTests(const DeviceInfo& info) {
  // Empty / unknown
  ExpectEq(info.ResolveDesktopEnvironment({}, ""), DesktopEnvironment::Unknown, "empty");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=sway"}, "Arch Linux"),
           DesktopEnvironment::Unknown, "unknown_session_and_os");
  ExpectEq(info.ResolveDesktopEnvironment({"MALFORMED", "=no_key", "XDG_CURRENT_DESKTOP="}, ""),
           DesktopEnvironment::Unknown, "malformed_entries");

  // XDG_CURRENT_DESKTOP direct and colon-separated values
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=GNOME"}, ""),
           DesktopEnvironment::Gnome, "xdg_gnome");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=gnome-classic:GNOME"}, ""),
           DesktopEnvironment::Gnome, "xdg_gnome_classic");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=pop:GNOME"}, ""),
           DesktopEnvironment::Gnome, "xdg_pop_gnome");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=ubuntu:GNOME"}, ""),
           DesktopEnvironment::Ubuntu, "xdg_ubuntu_gnome");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=GNOME:ubuntu"}, ""),
           DesktopEnvironment::Ubuntu, "xdg_gnome_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=UBUNTU:gnome"}, ""),
           DesktopEnvironment::Ubuntu, "xdg_ubuntu_gnome_case_insensitive");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=KDE"}, ""), DesktopEnvironment::Kde,
           "xdg_kde");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=plasma"}, ""),
           DesktopEnvironment::Kde, "xdg_plasma");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=Hyprland"}, ""),
           DesktopEnvironment::Hyprland, "xdg_hyprland");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=Omarchy"}, ""),
           DesktopEnvironment::Omarchy, "xdg_omarchy");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=XFCE"}, ""),
           DesktopEnvironment::Xfce, "xdg_xfce");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=X-Cinnamon"}, ""),
           DesktopEnvironment::Cinnamon, "xdg_x_cinnamon");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=MATE"}, ""),
           DesktopEnvironment::Mate, "xdg_mate");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=LXQt"}, ""),
           DesktopEnvironment::Lxqt, "xdg_lxqt");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=Unity"}, ""),
           DesktopEnvironment::Unity, "xdg_unity");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=Unity:Unity7:ubuntu"}, ""),
           DesktopEnvironment::Unity, "xdg_unity_ubuntu");

  // Fallback session variables & precedence
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_SESSION_DESKTOP=plasma"}, ""),
           DesktopEnvironment::Kde, "session_desktop_plasma");
  ExpectEq(info.ResolveDesktopEnvironment(
               {"DESKTOP_SESSION=/usr/share/xsessions/plasma.desktop"}, ""),
           DesktopEnvironment::Kde, "desktop_session_path");
  ExpectEq(info.ResolveDesktopEnvironment({"GDMSESSION=gnome-xorg"}, ""),
           DesktopEnvironment::Gnome, "gdmsession_gnome_xorg");
  ExpectEq(info.ResolveDesktopEnvironment(
               {"GDMSESSION=xfce", "DESKTOP_SESSION=mate", "XDG_SESSION_DESKTOP=kde",
                "XDG_CURRENT_DESKTOP=ubuntu:GNOME"},
               ""),
           DesktopEnvironment::Ubuntu, "precedence_xdg_current_over_others");

  // Session-specific markers
  ExpectEq(info.ResolveDesktopEnvironment({"OMARCHY_PATH=/opt/omarchy"}, ""),
           DesktopEnvironment::Omarchy, "omarchy_path_only");
  ExpectEq(info.ResolveDesktopEnvironment({"OMARCHY_STATE_DIR=/tmp/omarchy"}, ""),
           DesktopEnvironment::Omarchy, "omarchy_state_dir_only");
  ExpectEq(info.ResolveDesktopEnvironment(
               {"XDG_CURRENT_DESKTOP=Hyprland", "HYPRLAND_INSTANCE_SIGNATURE=sig1",
                "OMARCHY_PATH=/opt/omarchy"},
               ""),
           DesktopEnvironment::Omarchy, "omarchy_refines_hyprland");
  ExpectEq(info.ResolveDesktopEnvironment(
               {"XDG_CURRENT_DESKTOP=KDE", "OMARCHY_PATH=/opt/omarchy"}, ""),
           DesktopEnvironment::Kde, "explicit_non_hyprland_wins_over_omarchy_path");
  ExpectEq(info.ResolveDesktopEnvironment({"HYPRLAND_INSTANCE_SIGNATURE=sig1"}, ""),
           DesktopEnvironment::Hyprland, "hyprland_signature_only");
  ExpectEq(info.ResolveDesktopEnvironment({"KDE_FULL_SESSION=true"}, ""), DesktopEnvironment::Kde,
           "kde_full_session_true");
  ExpectEq(info.ResolveDesktopEnvironment({"KDE_FULL_SESSION=false"}, ""),
           DesktopEnvironment::Unknown, "kde_full_session_false");
  ExpectEq(info.ResolveDesktopEnvironment({"KDE_FULL_SESSION=0"}, ""), DesktopEnvironment::Unknown,
           "kde_full_session_zero");

  // Explicit session preferred over OS name fallback
  ExpectEq(info.ResolveDesktopEnvironment({}, "Ubuntu"), DesktopEnvironment::Ubuntu,
           "os_fallback_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({}, "Omarchy"), DesktopEnvironment::Omarchy,
           "os_fallback_omarchy");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=KDE"}, "Ubuntu"),
           DesktopEnvironment::Kde, "explicit_kde_over_ubuntu_os");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=GNOME"}, "Ubuntu"),
           DesktopEnvironment::Gnome, "explicit_gnome_over_ubuntu_os");

  // Substring false positive avoidance
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=community"}, ""),
           DesktopEnvironment::Unknown, "no_substring_unity");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=ultimate:animate"}, ""),
           DesktopEnvironment::Unknown, "no_substring_mate");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=notgnome"}, ""),
           DesktopEnvironment::Unknown, "no_substring_gnome");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=mykde"}, ""),
           DesktopEnvironment::Unknown, "no_substring_kde");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=kubuntu"}, ""),
           DesktopEnvironment::Kde, "kubuntu_is_kde_not_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=xubuntu"}, ""),
           DesktopEnvironment::Xfce, "xubuntu_is_xfce_not_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({"XDG_CURRENT_DESKTOP=lubuntu"}, ""),
           DesktopEnvironment::Lxqt, "lubuntu_is_lxqt_not_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({"DESKTOP_SESSION=ubuntu-mate"}, ""),
           DesktopEnvironment::Mate, "ubuntu_mate_is_mate_not_ubuntu");
  ExpectEq(info.ResolveDesktopEnvironment({}, "notubuntu"), DesktopEnvironment::Unknown,
           "no_substring_os_ubuntu");
}

#if defined(__linux__) && !defined(__ANDROID__)
struct ScopedEnvRestore {
  static constexpr const char* kKeys[] = {
      "XDG_CURRENT_DESKTOP",         "XDG_SESSION_DESKTOP", "DESKTOP_SESSION",
      "GDMSESSION",                  "OMARCHY_PATH",        "OMARCHY_STATE_DIR",
      "HYPRLAND_INSTANCE_SIGNATURE", "KDE_FULL_SESSION",
  };
  struct Saved {
    const char* key;
    bool present;
    std::string value;
  };
  std::vector<Saved> saved;

  ScopedEnvRestore() {
    for (const char* key : kKeys) {
      const char* val = std::getenv(key);
      saved.push_back({key, val != nullptr, val ? val : ""});
      unsetenv(key);
    }
  }
  ~ScopedEnvRestore() {
    for (const auto& item : saved) {
      if (item.present) {
        setenv(item.key, item.value.c_str(), 1);
      } else {
        unsetenv(item.key);
      }
    }
  }
};

void RunLiveProcessTests(const DeviceInfo& info) {
  ScopedEnvRestore guard;

  setenv("XDG_CURRENT_DESKTOP", "ubuntu:GNOME", 1);
  ExpectEq(info.GetDesktopEnvironment(), DesktopEnvironment::Ubuntu, "live_ubuntu_gnome");

  setenv("XDG_CURRENT_DESKTOP", "KDE", 1);
  ExpectEq(info.GetDesktopEnvironment(), DesktopEnvironment::Kde, "live_kde");

  setenv("XDG_CURRENT_DESKTOP", "Hyprland", 1);
  setenv("OMARCHY_PATH", "/tmp/omarchy", 1);
  ExpectEq(info.GetDesktopEnvironment(), DesktopEnvironment::Omarchy, "live_omarchy");
}
#else
void RunLiveProcessTests(const DeviceInfo& info) {
  ExpectEq(info.GetDesktopEnvironment(), DesktopEnvironment::Unknown, "non_linux_unknown");
}
#endif

}  // namespace

int main() {
  const DeviceInfo& info = DeviceInfo::GetInstance();
  RunSyntheticTests(info);
  RunLiveProcessTests(info);
  if (g_failures > 0) {
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
  }
  return 0;
}
