// Tests for the internal logger (foundation/log.h): level parsing, the
// default-off contract, level filtering, lazy message evaluation and file output.

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "../src/application.h"
#include "../src/foundation/log.h"

namespace {

using namespace nativeapi::detail;

int g_failures = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  } else {
    std::cout << "  ok: " << what << std::endl;
  }
}

std::string ReadFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

int Touch(int* counter) {
  ++*counter;
  return *counter;
}

void TestParse() {
  LogLevel level = LogLevel::Off;
  Check(ParseLogLevel("debug", &level) && level == LogLevel::Debug, "parse debug");
  Check(ParseLogLevel(" WARN ", &level) && level == LogLevel::Warning, "parse WARN, trimmed");
  Check(ParseLogLevel("warning", &level) && level == LogLevel::Warning, "parse warning");
  Check(ParseLogLevel("trace", &level) && level == LogLevel::Trace, "parse trace");
  Check(ParseLogLevel("1", &level) && level == LogLevel::Debug, "parse 1 as debug");
  Check(ParseLogLevel("off", &level) && level == LogLevel::Off, "parse off");
  Check(!ParseLogLevel("loud", &level), "reject unknown level");
  Check(!ParseLogLevel("", &level), "reject empty");
}

void TestDefaultOff() {
  // ctest runs without NATIVEAPI_LOG / NATIVEAPI_LOG_FILE in the environment.
  if (!std::getenv("NATIVEAPI_LOG") && !std::getenv("NATIVEAPI_LOG_FILE")) {
    Check(GetLogLevel() == LogLevel::Off, "logging is off by default");
    Check(!IsLogEnabled(LogLevel::Error), "error is disabled by default");
  }
  int evaluated = 0;
  SetLogLevel(LogLevel::Off);
  NATIVEAPI_LOG_ERROR("Test", "value=" << Touch(&evaluated));
  Check(evaluated == 0, "disabled message is not evaluated");
}

void TestFileOutput() {
  std::string path = "nativeapi_log_test_output.log";
  std::remove(path.c_str());

  Check(SetLogFile(path), "SetLogFile opens the file");
  Check(GetLogFile() == path, "GetLogFile returns the path");

  SetLogLevel(LogLevel::Info);
  int evaluated = 0;
  NATIVEAPI_LOG_DEBUG("Test", "hidden " << Touch(&evaluated));
  NATIVEAPI_LOG_INFO("Test", "visible " << 42);
  NATIVEAPI_LOG_ERROR("Window", "boom");
  Check(evaluated == 0, "below-level message is not evaluated");

  std::string content = ReadFile(path);
  Check(content.find("hidden") == std::string::npos, "debug is filtered at info");
  Check(content.find(" I nativeapi/Test: visible 42 (log_test.cpp:") != std::string::npos,
        "info line has level, tag, message and source");
  Check(content.find(" E nativeapi/Window: boom") != std::string::npos, "error line written");

  Check(SetLogFile(""), "empty path closes the file");
  Check(GetLogFile().empty(), "GetLogFile is empty after closing");
  Check(!SetLogFile("/nonexistent-dir-for-nativeapi/x.log"), "unopenable file fails");

  SetLogLevel(LogLevel::Off);
  std::remove(path.c_str());
}

void TestApplicationApi() {
  auto& app = nativeapi::Application::GetInstance();
  std::string path = "nativeapi_log_app_api_test.log";
  std::remove(path.c_str());

  app.SetLogLevel(nativeapi::LogLevel::Warning);
  Check(app.GetLogLevel() == nativeapi::LogLevel::Warning, "Application::GetLogLevel returns Warning");
  Check(GetLogLevel() == LogLevel::Warning, "Application::SetLogLevel maps to internal level");

  Check(app.SetLogFile(path), "Application::SetLogFile opens file");
  Check(app.GetLogFile() == path, "Application::GetLogFile returns path");

  NATIVEAPI_LOG_INFO("AppApi", "filtered info");
  NATIVEAPI_LOG_WARN("AppApi", "emitted warn");

  std::string content = ReadFile(path);
  Check(content.find("filtered info") == std::string::npos, "info filtered via Application API");
  Check(content.find("W nativeapi/AppApi: emitted warn") != std::string::npos,
        "warn written via Application API");

  Check(app.SetLogFile(""), "Application::SetLogFile empty restores console");
  Check(app.GetLogFile().empty(), "Application::GetLogFile empty after reset");
  app.SetLogLevel(nativeapi::LogLevel::Off);
  Check(app.GetLogLevel() == nativeapi::LogLevel::Off, "Application::SetLogLevel Off disables");

  std::remove(path.c_str());
}

}  // namespace

int main() {
  TestParse();
  TestDefaultOff();
  TestFileOutput();
  TestApplicationApi();
  if (g_failures) {
    std::cerr << g_failures << " failure(s)" << std::endl;
    return 1;
  }
  std::cout << "all log tests passed" << std::endl;
  return 0;
}
