#pragma once

// Internal diagnostic logging for the whole library.
//
// NOT public API: this header is never included from a public header or from
// include/nativeapi.h, and it is not in codegen's API_HEADERS, so nothing here
// reaches the C ABI or any binding. Use it from .cpp/.mm files only.
//
// Logging is OFF by default. Turn it on from the environment of the host
// process — no rebuild, no API call:
//
//   NATIVEAPI_LOG=debug                 # trace | debug | info | warn | error | off
//   NATIVEAPI_LOG_FILE=/tmp/nativeapi.log
//
// NATIVEAPI_LOG_FILE alone enables the `debug` level. With a file configured,
// lines are appended to it (UTF-8 path, flushed per line); otherwise they go to
// the platform console: stderr on desktop (plus OutputDebugString on Windows),
// logcat on Android, hilog on OpenHarmony.
//
// In-process code (tests, a host embedding core directly) can override the
// environment with SetLogLevel() / SetLogFile().
//
// Usage — the message is a stream expression, evaluated only when the level is
// enabled, so a disabled log statement costs one atomic load:
//
//   NATIVEAPI_LOG_DEBUG("Window", "created id=" << id << " size=" << w << "x" << h);
//   NATIVEAPI_LOG_ERROR("TrayIcon", "D-Bus connection failed: " << error->message);

#include <sstream>
#include <string>

namespace nativeapi {
namespace detail {

/// Severity, lowest first. `Off` disables everything.
enum class LogLevel : int {
  Trace = 0,
  Debug = 1,
  Info = 2,
  Warning = 3,
  Error = 4,
  Off = 5,
};

/// True when a message of `level` would be written. Initializes from the
/// environment on first use.
bool IsLogEnabled(LogLevel level);

/// Sets the minimum level written. `LogLevel::Off` disables logging.
void SetLogLevel(LogLevel level);

/// Returns the current minimum level.
LogLevel GetLogLevel();

/// Redirects output to `path` (UTF-8), appending. An empty path closes the file
/// and returns output to the platform console. Returns false, and keeps the
/// previous destination, when the file cannot be opened.
bool SetLogFile(const std::string& path);

/// Returns the current log file path, empty when logging to the console.
std::string GetLogFile();

/// Parses "trace", "debug", "info", "warn"/"warning", "error", "off"
/// (case-insensitive; "1"/"true"/"on" mean debug, "0"/"false"/"none" mean off).
/// Returns false for anything else.
bool ParseLogLevel(const std::string& text, LogLevel* level);

/// Writes one line. Prefer the NATIVEAPI_LOG_* macros, which skip formatting
/// when the level is disabled.
void LogWrite(LogLevel level,
              const char* tag,
              const std::string& message,
              const char* file,
              int line);

}  // namespace detail
}  // namespace nativeapi

#define NATIVEAPI_LOG(level, tag, expr)                                                  \
  do {                                                                                   \
    if (::nativeapi::detail::IsLogEnabled(level)) {                                      \
      std::ostringstream nativeapi_log_stream_;                                          \
      nativeapi_log_stream_ << expr;                                                     \
      ::nativeapi::detail::LogWrite(level, tag, nativeapi_log_stream_.str(), __FILE__,   \
                                    __LINE__);                                           \
    }                                                                                    \
  } while (0)

#define NATIVEAPI_LOG_TRACE(tag, expr) \
  NATIVEAPI_LOG(::nativeapi::detail::LogLevel::Trace, tag, expr)
#define NATIVEAPI_LOG_DEBUG(tag, expr) \
  NATIVEAPI_LOG(::nativeapi::detail::LogLevel::Debug, tag, expr)
#define NATIVEAPI_LOG_INFO(tag, expr) \
  NATIVEAPI_LOG(::nativeapi::detail::LogLevel::Info, tag, expr)
#define NATIVEAPI_LOG_WARN(tag, expr) \
  NATIVEAPI_LOG(::nativeapi::detail::LogLevel::Warning, tag, expr)
#define NATIVEAPI_LOG_ERROR(tag, expr) \
  NATIVEAPI_LOG(::nativeapi::detail::LogLevel::Error, tag, expr)
