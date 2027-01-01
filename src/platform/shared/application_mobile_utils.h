#pragma once

// Portable internal helpers for application locale normalization, memory
// pressure mapping, and three-state mobile lifecycle phase transitions.
// Kept free of platform SDK headers and unrelated modules so host CTest suites
// can verify every branch directly without widening modules.json closures.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../application.h"

namespace nativeapi::detail {

inline std::string TrimLocaleWhitespace(const std::string& input) {
  size_t start = 0;
  while (start < input.size() &&
         std::isspace(static_cast<unsigned char>(input[start])) != 0) {
    ++start;
  }
  size_t end = input.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
    --end;
  }
  return input.substr(start, end - start);
}

inline std::string LocaleToLowerAscii(std::string value) {
  for (char& ch : value) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return value;
}

inline std::string LocaleToUpperAscii(std::string value) {
  for (char& ch : value) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }
  return value;
}

inline bool LocaleIsAllAlphaAscii(const std::string& value) {
  if (value.empty()) {
    return false;
  }
  for (char ch : value) {
    if (std::isalpha(static_cast<unsigned char>(ch)) == 0) {
      return false;
    }
  }
  return true;
}

inline bool LocaleIsAllDigitAscii(const std::string& value) {
  if (value.empty()) {
    return false;
  }
  for (char ch : value) {
    if (std::isdigit(static_cast<unsigned char>(ch)) == 0) {
      return false;
    }
  }
  return true;
}

inline bool LocaleIsExtensionSingleton(const std::string& token) {
  return token.size() == 1 &&
         std::isalnum(static_cast<unsigned char>(token[0])) != 0;
}

// Normalizes platform locale strings (e.g. "zh_Hans_CN", "zh_CN_#Hans",
// "en_US.UTF-8", "en-US@calendar=gregorian") into canonical BCP-47 tags
// ("zh-Hans-CN", "en-US"). Returns "" for empty or POSIX "C"/"POSIX" locales.
inline std::string NormalizeBcp47Locale(const std::string& raw) {
  std::string s = TrimLocaleWhitespace(raw);
  if (s.empty()) {
    return "";
  }

  const size_t dot_pos = s.find('.');
  if (dot_pos != std::string::npos) {
    s.resize(dot_pos);
  }
  const size_t at_pos = s.find('@');
  if (at_pos != std::string::npos) {
    s.resize(at_pos);
  }
  s = TrimLocaleWhitespace(s);
  if (s.empty()) {
    return "";
  }

  const std::string upper_check = LocaleToUpperAscii(s);
  if (upper_check == "C" || upper_check == "POSIX") {
    return "";
  }

  std::vector<std::string> parts;
  std::string script_from_hash;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && (s[i] == '-' || s[i] == '_')) {
      ++i;
    }
    if (i >= s.size()) {
      break;
    }
    size_t j = i;
    while (j < s.size() && s[j] != '-' && s[j] != '_') {
      ++j;
    }
    std::string token = s.substr(i, j - i);
    i = j;
    if (token.empty()) {
      continue;
    }
    if (token[0] == '#') {
      std::string ext = token.substr(1);
      if (ext.size() == 4 && LocaleIsAllAlphaAscii(ext)) {
        script_from_hash = ext;
      }
      continue;
    }
    parts.push_back(std::move(token));
  }

  if (parts.empty()) {
    return "";
  }

  std::string language = LocaleToLowerAscii(parts[0]);
  std::string script;
  std::string region;
  std::vector<std::string> extras;
  bool in_extension = LocaleIsExtensionSingleton(parts[0]);

  for (size_t idx = 1; idx < parts.size(); ++idx) {
    const std::string& token = parts[idx];
    if (!in_extension && LocaleIsExtensionSingleton(token)) {
      in_extension = true;
    }
    if (in_extension) {
      extras.push_back(LocaleToLowerAscii(token));
    } else if (script.empty() && token.size() == 4 && LocaleIsAllAlphaAscii(token)) {
      script = LocaleToLowerAscii(token);
      script[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(script[0])));
    } else if (region.empty() &&
               ((token.size() == 2 && LocaleIsAllAlphaAscii(token)) ||
                (token.size() == 3 && LocaleIsAllDigitAscii(token)))) {
      region = LocaleToUpperAscii(token);
    } else {
      extras.push_back(LocaleToLowerAscii(token));
    }
  }

  if (script.empty() && !script_from_hash.empty()) {
    script = LocaleToLowerAscii(script_from_hash);
    script[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(script[0])));
  }

  std::string out = language;
  if (!script.empty()) {
    out += "-";
    out += script;
  }
  if (!region.empty()) {
    out += "-";
    out += region;
  }
  for (const auto& extra : extras) {
    out += "-";
    out += extra;
  }
  return out;
}

// Normalizes, filters out empty/POSIX sentinel ("C"/"POSIX") entries, and
// deduplicates a priority-ordered list of raw locale/language tags while
// preserving first-seen order. If the resulting list is empty and
// `fallback_locale` normalizes to a non-empty tag, returns `{normalized}`.
inline std::vector<std::string> NormalizePreferredLanguages(
    const std::vector<std::string>& raw_languages,
    const std::string& fallback_locale = "") {
  std::vector<std::string> result;
  result.reserve(raw_languages.size());
  for (const auto& raw : raw_languages) {
    std::string normalized = NormalizeBcp47Locale(raw);
    if (normalized.empty()) {
      continue;
    }
    if (std::find(result.begin(), result.end(), normalized) == result.end()) {
      result.push_back(std::move(normalized));
    }
  }
  if (result.empty() && !fallback_locale.empty()) {
    std::string fallback = NormalizeBcp47Locale(fallback_locale);
    if (!fallback.empty()) {
      result.push_back(std::move(fallback));
    }
  }
  return result;
}

// Maps Android ComponentCallbacks2 TRIM_MEMORY_* constants to MemoryPressureLevel.
// TRIM_MEMORY_UI_HIDDEN (20) is a normal background transition, not memory pressure.
inline std::optional<MemoryPressureLevel> AndroidTrimMemoryToPressureLevel(int trim_level) {
  constexpr int kTrimMemoryRunningModerate = 5;
  constexpr int kTrimMemoryRunningLow = 10;
  constexpr int kTrimMemoryRunningCritical = 15;
  constexpr int kTrimMemoryUiHidden = 20;
  constexpr int kTrimMemoryBackground = 40;
  constexpr int kTrimMemoryModerate = 60;
  constexpr int kTrimMemoryComplete = 80;

  if (trim_level == kTrimMemoryUiHidden) {
    return std::nullopt;
  }
  if (trim_level == kTrimMemoryRunningCritical || trim_level >= kTrimMemoryComplete) {
    return MemoryPressureLevel::Critical;
  }
  if (trim_level == kTrimMemoryRunningLow || trim_level >= kTrimMemoryModerate) {
    return MemoryPressureLevel::Low;
  }
  if (trim_level == kTrimMemoryRunningModerate || trim_level >= kTrimMemoryBackground) {
    return MemoryPressureLevel::Moderate;
  }
  return std::nullopt;
}

// Maps OpenHarmony AbilityConstant.MemoryLevel to MemoryPressureLevel.
inline std::optional<MemoryPressureLevel> OhosMemoryLevelToPressureLevel(int32_t level) {
  switch (level) {
    case 0:  // MEMORY_LEVEL_MODERATE
      return MemoryPressureLevel::Moderate;
    case 1:  // MEMORY_LEVEL_LOW
      return MemoryPressureLevel::Low;
    case 2:  // MEMORY_LEVEL_CRITICAL
      return MemoryPressureLevel::Critical;
    default:
      return std::nullopt;
  }
}

// Three-state lifecycle phase machine for Android Activity lifecycle events.
class AndroidLifecyclePhaseMachine {
 public:
  enum class Step {
    Created = 0,
    Started = 1,
    Resumed = 2,
    Paused = 3,
    Stopped = 4,
    Destroyed = 5,
  };

  struct Transition {
    std::vector<ApplicationLifecyclePhase> phases;
    bool emit_activated = false;
    bool emit_deactivated = false;
  };

  ApplicationLifecyclePhase CurrentPhase() const { return phase_; }

  Transition Apply(Step step) {
    Transition result;
    switch (step) {
      case Step::Created:
        break;
      case Step::Started:
        ++started_count_;
        break;
      case Step::Resumed:
        ++resumed_count_;
        if (started_count_ < resumed_count_) {
          started_count_ = resumed_count_;
        }
        if (phase_ != ApplicationLifecyclePhase::Active) {
          phase_ = ApplicationLifecyclePhase::Active;
          result.emit_activated = true;
          result.phases.push_back(ApplicationLifecyclePhase::Active);
        }
        break;
      case Step::Paused:
        if (resumed_count_ > 0) {
          --resumed_count_;
        }
        if (resumed_count_ == 0 && phase_ == ApplicationLifecyclePhase::Active) {
          phase_ = ApplicationLifecyclePhase::Inactive;
          result.emit_deactivated = true;
          result.phases.push_back(ApplicationLifecyclePhase::Inactive);
        }
        break;
      case Step::Stopped:
        if (started_count_ > 0) {
          --started_count_;
        }
        if (started_count_ == 0 && resumed_count_ == 0) {
          if (phase_ == ApplicationLifecyclePhase::Active) {
            phase_ = ApplicationLifecyclePhase::Inactive;
            result.emit_deactivated = true;
            result.phases.push_back(ApplicationLifecyclePhase::Inactive);
          }
          if (phase_ != ApplicationLifecyclePhase::Background) {
            phase_ = ApplicationLifecyclePhase::Background;
            result.phases.push_back(ApplicationLifecyclePhase::Background);
          }
        }
        break;
      case Step::Destroyed:
        if (started_count_ == 0 && resumed_count_ == 0) {
          if (phase_ == ApplicationLifecyclePhase::Active) {
            phase_ = ApplicationLifecyclePhase::Inactive;
            result.emit_deactivated = true;
            result.phases.push_back(ApplicationLifecyclePhase::Inactive);
          }
          if (phase_ != ApplicationLifecyclePhase::Background) {
            phase_ = ApplicationLifecyclePhase::Background;
            result.phases.push_back(ApplicationLifecyclePhase::Background);
          }
        }
        break;
    }
    return result;
  }

 private:
  ApplicationLifecyclePhase phase_ = ApplicationLifecyclePhase::Inactive;
  int started_count_ = 0;
  int resumed_count_ = 0;
};

// Three-state lifecycle phase machine for OpenHarmony UIAbility callbacks.
class OhosLifecyclePhaseMachine {
 public:
  struct Transition {
    std::vector<ApplicationLifecyclePhase> phases;
    bool emit_activated = false;
    bool emit_deactivated = false;
  };

  ApplicationLifecyclePhase CurrentPhase() const { return phase_; }

  void Reset(ApplicationLifecyclePhase initial = ApplicationLifecyclePhase::Inactive) {
    phase_ = initial;
  }

  Transition OnForeground() {
    Transition result;
    if (phase_ != ApplicationLifecyclePhase::Active) {
      phase_ = ApplicationLifecyclePhase::Active;
      result.emit_activated = true;
      result.phases.push_back(ApplicationLifecyclePhase::Active);
    }
    return result;
  }

  Transition OnInactive() {
    Transition result;
    if (phase_ == ApplicationLifecyclePhase::Active) {
      phase_ = ApplicationLifecyclePhase::Inactive;
      result.emit_deactivated = true;
      result.phases.push_back(ApplicationLifecyclePhase::Inactive);
    }
    return result;
  }

  Transition OnBackground() {
    Transition result;
    if (phase_ == ApplicationLifecyclePhase::Active) {
      phase_ = ApplicationLifecyclePhase::Inactive;
      result.emit_deactivated = true;
      result.phases.push_back(ApplicationLifecyclePhase::Inactive);
    }
    if (phase_ != ApplicationLifecyclePhase::Background) {
      phase_ = ApplicationLifecyclePhase::Background;
      result.phases.push_back(ApplicationLifecyclePhase::Background);
    }
    return result;
  }

  Transition OnDestroy() { return OnBackground(); }

 private:
  ApplicationLifecyclePhase phase_ = ApplicationLifecyclePhase::Background;
};

}  // namespace nativeapi::detail
