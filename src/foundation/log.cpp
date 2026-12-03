#include "log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#if defined(__ANDROID__)
#include <android/log.h>
#elif defined(__OHOS__)
#include <hilog/log.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nativeapi {
namespace detail {
namespace {

constexpr const char* kLevelEnv = "NATIVEAPI_LOG";
constexpr const char* kFileEnv = "NATIVEAPI_LOG_FILE";

struct LoggerState {
  std::atomic<int> level{static_cast<int>(LogLevel::Off)};
  std::mutex mutex;  // guards file, file_path and every write
  std::ofstream file;
  std::string file_path;
};

#if defined(_WIN32)
std::string WideToUtf8(const wchar_t* text) {
  int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) return {};
  std::string out(static_cast<size_t>(size - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWide(const std::string& text) {
  int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
  if (size <= 1) return {};
  std::wstring out(static_cast<size_t>(size - 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), size);
  return out;
}
#endif

// Environment variable as UTF-8; empty when unset.
std::string GetEnv(const char* name) {
#if defined(_WIN32)
  std::wstring wide_name(name, name + std::char_traits<char>::length(name));
  const wchar_t* value = _wgetenv(wide_name.c_str());
  return value ? WideToUtf8(value) : std::string();
#else
  const char* value = std::getenv(name);
  return value ? std::string(value) : std::string();
#endif
}

// Caller holds state.mutex.
bool OpenFileLocked(LoggerState& state, const std::string& path) {
  std::ofstream file;
  try {
    file.open(std::filesystem::u8path(path), std::ios::out | std::ios::app | std::ios::binary);
  } catch (...) {
    return false;
  }
  if (!file.is_open()) return false;
  if (state.file.is_open()) state.file.close();
  state.file = std::move(file);
  state.file_path = path;
  return true;
}

void WriteConsole(LogLevel level, const std::string& line) {
#if defined(__ANDROID__)
  int priority = ANDROID_LOG_VERBOSE;
  switch (level) {
    case LogLevel::Trace: priority = ANDROID_LOG_VERBOSE; break;
    case LogLevel::Debug: priority = ANDROID_LOG_DEBUG; break;
    case LogLevel::Info: priority = ANDROID_LOG_INFO; break;
    case LogLevel::Warning: priority = ANDROID_LOG_WARN; break;
    default: priority = ANDROID_LOG_ERROR; break;
  }
  __android_log_write(priority, "nativeapi", line.c_str());
#elif defined(__OHOS__)
  ::LogLevel priority = LOG_DEBUG;
  switch (level) {
    case LogLevel::Trace:
    case LogLevel::Debug: priority = LOG_DEBUG; break;
    case LogLevel::Info: priority = LOG_INFO; break;
    case LogLevel::Warning: priority = LOG_WARN; break;
    default: priority = LOG_ERROR; break;
  }
  OH_LOG_Print(LOG_APP, priority, 0x0001, "nativeapi", "%{public}s", line.c_str());
#else
  (void)level;
  std::string text = line + "\n";
  std::fputs(text.c_str(), stderr);
  std::fflush(stderr);
#if defined(_WIN32)
  // GUI processes usually have no console; the debugger output still works.
  OutputDebugStringW(Utf8ToWide(text).c_str());
#endif
#endif
}

void InitializeFromEnvironment(LoggerState& state) {
  LogLevel level = LogLevel::Off;
  bool has_level = ParseLogLevel(GetEnv(kLevelEnv), &level);
  std::string path = GetEnv(kFileEnv);
  if (!path.empty() && !has_level) level = LogLevel::Debug;
  state.level.store(static_cast<int>(level), std::memory_order_relaxed);
  if (!path.empty() && level != LogLevel::Off && !OpenFileLocked(state, path)) {
    WriteConsole(LogLevel::Warning,
                 std::string("W nativeapi/Log: cannot open ") + kFileEnv + "=" + path +
                     "; logging to the console instead");
  }
}

// Leaked on purpose: logging must keep working from static destructors.
LoggerState& State() {
  static LoggerState* state = [] {
    auto* s = new LoggerState();
    InitializeFromEnvironment(*s);
    return s;
  }();
  return *state;
}

char LevelLetter(LogLevel level) {
  switch (level) {
    case LogLevel::Trace: return 'T';
    case LogLevel::Debug: return 'D';
    case LogLevel::Info: return 'I';
    case LogLevel::Warning: return 'W';
    case LogLevel::Error: return 'E';
    default: return '?';
  }
}

const char* BaseName(const char* path) {
  if (!path) return "";
  const char* base = path;
  for (const char* p = path; *p; ++p) {
    if (*p == '/' || *p == '\\') base = p + 1;
  }
  return base;
}

std::string Timestamp() {
  using namespace std::chrono;
  auto now = system_clock::now();
  std::time_t seconds = system_clock::to_time_t(now);
  auto millis = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  char buffer[32];
  size_t n = std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local);
  std::snprintf(buffer + n, sizeof(buffer) - n, ".%03d", static_cast<int>(millis));
  return buffer;
}

}  // namespace

bool ParseLogLevel(const std::string& text, LogLevel* level) {
  std::string value;
  for (char c : text) {
    if (!std::isspace(static_cast<unsigned char>(c))) {
      value += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
  }
  LogLevel parsed;
  if (value == "trace" || value == "verbose") {
    parsed = LogLevel::Trace;
  } else if (value == "debug" || value == "1" || value == "true" || value == "on") {
    parsed = LogLevel::Debug;
  } else if (value == "info") {
    parsed = LogLevel::Info;
  } else if (value == "warn" || value == "warning") {
    parsed = LogLevel::Warning;
  } else if (value == "error") {
    parsed = LogLevel::Error;
  } else if (value == "off" || value == "0" || value == "false" || value == "none") {
    parsed = LogLevel::Off;
  } else {
    return false;
  }
  if (level) *level = parsed;
  return true;
}

bool IsLogEnabled(LogLevel level) {
  int current = State().level.load(std::memory_order_relaxed);
  return level != LogLevel::Off && static_cast<int>(level) >= current;
}

void SetLogLevel(LogLevel level) {
  State().level.store(static_cast<int>(level), std::memory_order_relaxed);
}

LogLevel GetLogLevel() {
  return static_cast<LogLevel>(State().level.load(std::memory_order_relaxed));
}

bool SetLogFile(const std::string& path) {
  LoggerState& state = State();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (path.empty()) {
    if (state.file.is_open()) state.file.close();
    state.file_path.clear();
    return true;
  }
  return OpenFileLocked(state, path);
}

std::string GetLogFile() {
  LoggerState& state = State();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.file_path;
}

void LogWrite(LogLevel level,
              const char* tag,
              const std::string& message,
              const char* file,
              int line) {
  if (!IsLogEnabled(level)) return;

  std::ostringstream out;
  out << Timestamp() << " [" << std::this_thread::get_id() << "] " << LevelLetter(level)
      << " nativeapi/" << (tag ? tag : "") << ": " << message;
  if (file) out << " (" << BaseName(file) << ":" << line << ")";
  std::string text = out.str();

  LoggerState& state = State();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.file.is_open()) {
    state.file << text << '\n';
    state.file.flush();
    if (state.file.good()) return;
  }
  WriteConsole(level, text);
}

}  // namespace detail
}  // namespace nativeapi
