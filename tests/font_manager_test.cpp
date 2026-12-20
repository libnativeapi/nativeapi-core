#include "../src/font_manager.h"
#include "../src/view.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <iostream>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

using nativeapi::FontFamilyInfo;
using nativeapi::FontListChangedEvent;
using nativeapi::FontManager;
using nativeapi::Size;
using nativeapi::TextMeasureOptions;
using nativeapi::View;

namespace {

std::string ToLower(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  check(FontManager::IsSupported(), "FontManager::IsSupported() is true on desktop");

  FontManager& fm = FontManager::GetInstance();
  const std::vector<std::string> families = fm.GetFamilies();
  check(!families.empty(), "enumerated font families list is non-empty");

  // Deduplication check: no case-insensitive duplicate family names across weights.
  std::unordered_set<std::string> seen;
  bool has_duplicates = false;
  for (const auto& name : families) {
    check(!name.empty(), "family name is non-empty");
    const std::string key = ToLower(name);
    if (!seen.insert(key).second) {
      has_duplicates = true;
    }
  }
  check(!has_duplicates, "no duplicate font families across weights/styles");

  // Display names map aligns 1:1 with GetFamilies().
  const std::map<std::string, std::string> display_map = fm.GetFamilyDisplayNames();
  check(display_map.size() == families.size(),
        "GetFamilyDisplayNames() has one entry per enumerated family");

  // Look up a known family and confirm it can be passed directly to View::MeasureText().
  const std::string& first_family = families.front();
  check(fm.HasFamily(first_family), "HasFamily returns true for enumerated family");
  const FontFamilyInfo info = fm.GetFamilyInfo(first_family);
  check(info.is_available, "GetFamilyInfo.is_available is true");
  check(info.name == first_family, "GetFamilyInfo.name matches canonical renderable name");
  check(!info.display_name.empty(), "GetFamilyInfo.display_name is non-empty");

  // Case-insensitive lookup works.
  check(fm.HasFamily(ToLower(first_family)), "HasFamily supports case-insensitive lookup");

  TextMeasureOptions measure_opts;
  measure_opts.font_family = info.name;
  measure_opts.font_size = 14.0;
  const Size measured = View::MeasureText("Hello Typography", measure_opts);
  check(measured.width > 0.0 && measured.height > 0.0,
        "canonical family name renders/measures via View::MeasureText");

#if defined(__APPLE__)
  check(fm.HasFamily("Helvetica"), "macOS enumerates Helvetica");
  const FontFamilyInfo menlo = fm.GetFamilyInfo("Menlo");
  check(menlo.is_available && menlo.is_monospace, "macOS marks Menlo as available monospace");
#endif

  // Missing / removed font family semantics.
  check(!fm.HasFamily("NonExistentNativeApiFontFamily_99999"),
        "HasFamily returns false for missing/removed family");
  const FontFamilyInfo missing = fm.GetFamilyInfo("NonExistentNativeApiFontFamily_99999");
  check(!missing.is_available && missing.name.empty() && missing.display_name.empty(),
        "GetFamilyInfo returns unavailable info for missing/removed family");
  check(!fm.HasFamily(""), "HasFamily returns false for empty string");

  // Listener subscribe/unsubscribe lifecycle + Refresh().
  std::atomic<int> change_events{0};
  const size_t listener_id =
      fm.AddListener<FontListChangedEvent>([&](const FontListChangedEvent&) {
        change_events.fetch_add(1);
      });
  check(listener_id != 0, "AddListener returns non-zero id");
  check(fm.Refresh(), "Refresh succeeds while listening");
  fm.RemoveListener(listener_id);
  check(fm.GetTotalListenerCount() == 0, "listener removed cleanly");
  check(fm.Refresh(), "Refresh succeeds after unsubscribing");
  check(change_events.load() == 0, "no spurious FontListChangedEvent when font list unchanged");

  if (failures == 0) {
    std::cout << "PASS: font_manager_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: font_manager_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
