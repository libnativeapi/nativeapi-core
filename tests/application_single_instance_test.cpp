#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "nativeapi.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
  if (!ok) {
    std::cerr << "FAIL: " << label << std::endl;
    ++g_failures;
  }
}

std::string CurrentProcessPath(const char* argv0) {
#ifdef _WIN32
  wchar_t buf[MAX_PATH * 4];
  DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
  if (len == 0) {
    return argv0 ? argv0 : "";
  }
  int utf8_len = WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(len), nullptr, 0, nullptr,
                                     nullptr);
  std::string out(utf8_len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(len), out.data(), utf8_len, nullptr,
                      nullptr);
  return out;
#else
  return argv0 ? argv0 : "";
#endif
}

int RunChild(const std::string& exe, const std::vector<std::string>& args) {
#ifdef _WIN32
  auto quote = [](const std::string& s) {
    std::string q = "\"";
    for (char c : s) {
      if (c == '"') {
        q += "\\\"";
      } else {
        q += c;
      }
    }
    q += "\"";
    return q;
  };
  std::string cmd = quote(exe);
  for (const auto& a : args) {
    cmd += " ";
    cmd += quote(a);
  }
  int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, nullptr, 0);
  std::wstring wcmd(wlen, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, wcmd.data(), wlen);

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                      &pi)) {
    return -1;
  }
  WaitForSingleObject(pi.hProcess, 10000);
  DWORD code = 99;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return static_cast<int>(code);
#else
  pid_t pid = fork();
  if (pid < 0) {
    return -1;
  }
  if (pid == 0) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(exe.c_str()));
    for (const auto& a : args) {
      argv.push_back(const_cast<char*>(a.c_str()));
    }
    argv.push_back(nullptr);
    execv(exe.c_str(), argv.data());
    _exit(127);
  }
  int status = 0;
  if (waitpid(pid, &status, 0) < 0) {
    return -1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void PumpEventsBriefly() {
  nativeapi::RunMainThreadLoopFor(20);
}

}  // namespace

int main(int argc, char** argv) {
  using namespace nativeapi;
  auto& app = Application::GetInstance();

  // Child mode: --secondary <id> <expect_locked:0|1> [forwarded args...]
  if (argc >= 4 && std::string(argv[1]) == "--secondary") {
    const std::string id = argv[2];
    const bool expect_locked = std::string(argv[3]) == "1";
    std::vector<std::string> forwarded;
    for (int i = 4; i < argc; ++i) {
      forwarded.emplace_back(argv[i]);
    }
    const bool acquired = app.RequestSingleInstanceLock(id, forwarded);
    if (acquired) {
      app.ReleaseSingleInstanceLock();
    }
    return (acquired == expect_locked) ? 0 : 2;
  }

  const std::string exe = CurrentProcessPath(argc > 0 ? argv[0] : "");
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  const std::string id = "com.libnativeapi.test.single_instance." + std::to_string(now_ms);
  const std::string other_id = id + ".other";

  // 1. Empty identifier must be rejected.
  Check(!app.RequestSingleInstanceLock(""), "Empty identifier should return false");
  Check(!app.HasSingleInstanceLock(), "HasSingleInstanceLock should be false initially");

  // 2. Acquire lock as primary instance.
  Check(app.RequestSingleInstanceLock(id), "Primary RequestSingleInstanceLock should succeed");
  Check(app.HasSingleInstanceLock(), "HasSingleInstanceLock should be true after acquisition");
  Check(app.IsSingleInstance(), "IsSingleInstance should reflect held lock");

  // 3. Re-requesting with same ID is idempotent; different ID is rejected.
  Check(app.RequestSingleInstanceLock(id), "Same identifier should return true");
  Check(!app.RequestSingleInstanceLock(other_id),
        "Different identifier while holding lock should return false");

  // 4. Listen for second-instance event and spawn a real secondary process.
  std::mutex ev_mutex;
  std::vector<std::string> received_args;
  std::string received_cwd;
  std::atomic<int> event_count{0};

  const size_t listener_id = app.AddListener<ApplicationSecondInstanceEvent>(
      [&](const ApplicationSecondInstanceEvent& ev) {
        std::lock_guard<std::mutex> lock(ev_mutex);
        received_args = ev.GetArguments();
        received_cwd = ev.GetWorkingDirectory();
        event_count.fetch_add(1);
      });

  const int child_rc =
      RunChild(exe, {"--secondary", id, "0", "--open", "hello world", "second_arg"});
  Check(child_rc == 0, "Secondary process should report lock denied (acquired == false)");

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (event_count.load() == 0 && std::chrono::steady_clock::now() < deadline) {
    PumpEventsBriefly();
  }

  Check(event_count.load() == 1, "Primary should receive ApplicationSecondInstanceEvent once");
  {
    std::lock_guard<std::mutex> lock(ev_mutex);
    Check(received_args.size() == 3 && received_args[0] == "--open" &&
              received_args[1] == "hello world" && received_args[2] == "second_arg",
          "Forwarded arguments should match exactly");
    Check(!received_cwd.empty(), "Forwarded working directory should be non-empty");
  }

  app.RemoveListener(listener_id);

  // 5. Release lock and confirm a new process can now acquire it.
  app.ReleaseSingleInstanceLock();
  Check(!app.HasSingleInstanceLock(), "HasSingleInstanceLock should be false after release");
  Check(!app.IsSingleInstance(), "IsSingleInstance should be false after release");

  const int after_release_rc = RunChild(exe, {"--secondary", id, "1"});
  Check(after_release_rc == 0,
        "Another process should acquire the lock after ReleaseSingleInstanceLock()");

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed." << std::endl;
    return 1;
  }
  std::cout << "PASS: application_single_instance_test" << std::endl;
  return 0;
}
