#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/launch_at_login.h"

int main() {
  namespace fs = std::filesystem;
  using nativeapi::LaunchAtLogin;
  char tmp[] = "/tmp/nativeapi-autostart-XXXXXX";
  if (!mkdtemp(tmp) || setenv("XDG_CONFIG_HOME", tmp, 1) != 0) return 1;
  const auto exe = fs::read_symlink("/proc/self/exe");
  const auto mount = exe.parent_path().string();
  unsetenv("APPIMAGE");
  unsetenv("APPDIR");
  const auto id = LaunchAtLogin().GetId();
  const std::string image = "/opt/Demo 1.0.AppImage";
  setenv("APPIMAGE", image.c_str(), 1);
  bool ok = LaunchAtLogin().GetExecutablePath() == exe;
  setenv("APPDIR", mount.substr(0, mount.size() - 1).c_str(), 1);
  ok &= LaunchAtLogin().GetExecutablePath() == exe;
  setenv("APPDIR", (mount + "/").c_str(), 1);
  LaunchAtLogin app;
  ok &= app.GetExecutablePath() == image && app.GetId() == id;
  ok &= app.Enable() && app.IsEnabled();
  std::ifstream entry(fs::path(tmp) / "autostart" / (id + ".desktop"));
  std::string line;
  bool found = false;
  while (std::getline(entry, line)) found |= line == "Exec=\"" + image + "\"";
  ok &= found && app.Disable();
  ok &= app.SetProgram("/opt/other", {}) && app.GetExecutablePath() == "/opt/other";
  fs::remove_all(tmp);
  if (!ok) std::cerr << "AppImage autostart regression\n";
  return ok ? 0 : 1;
}
