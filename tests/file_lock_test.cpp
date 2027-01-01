// FileLock: in-process and cross-process contention, unlock/relock, and the
// crash-safety property (the OS drops the lock when the holder exits).
#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../src/file_lock.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

// Child mode: try to lock `path` without blocking; exit 0 when the lock was
// acquired, 3 when it was refused.
int ChildTryLock(const std::string& path) {
  nativeapi::FileLock lock(path);
  return lock.TryLock() ? 0 : 3;
}

int RunChild(const std::string& exe, const std::string& path) {
#if defined(_WIN32)
  std::string cmd = "\"" + exe + "\" --child \"" + path + "\"";
  const int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, nullptr, 0);
  std::wstring wcmd(wlen, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, wcmd.data(), wlen);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
    return -1;
  WaitForSingleObject(pi.hProcess, 10000);
  DWORD code = 99;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return static_cast<int>(code);
#else
  pid_t pid = fork();
  if (pid < 0)
    return -1;
  if (pid == 0) {
    execl(exe.c_str(), exe.c_str(), "--child", path.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }
  int status = 0;
  if (waitpid(pid, &status, 0) < 0)
    return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  using nativeapi::FileLock;

  if (argc == 3 && std::string(argv[1]) == "--child")
    return ChildTryLock(argv[2]);

  Check(FileLock::IsSupported(), "file locks are supported on this platform");
  if (!FileLock::IsSupported()) {
    std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures (unsupported)"
              << std::endl;
    return g_failures == 0 ? 0 : 1;
  }

  const auto dir = std::filesystem::temp_directory_path() / "nativeapi_file_lock_test_249";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const std::string path = (dir / "helper.lock").string();

  FileLock owner(path);
  Check(owner.GetId() != nativeapi::IdAllocator::kInvalidId, "FileLock has a valid id");
  Check(owner.GetPath() == path, "GetPath() reports the configured path");
  Check(!owner.IsLocked(), "a new FileLock is not locked");
  Check(!owner.Unlock(), "Unlock() without a lock returns false");
  Check(owner.TryLock(), "TryLock() acquires a free lock");
  Check(owner.IsLocked(), "IsLocked() after TryLock()");
  Check(std::filesystem::exists(path), "the lock file is created on first lock");
  Check(owner.TryLock(), "TryLock() is idempotent for the holder");
  Check(owner.Lock(), "Lock() is idempotent for the holder");

  // A second object on the same path contends, in this process or another.
  FileLock contender(path);
  Check(!contender.TryLock(), "a second FileLock on the same path is refused");
  Check(!contender.IsLocked(), "the refused FileLock is not locked");
  Check(!contender.Unlock(), "Unlock() on a refused lock returns false");
  Check(RunChild(argv[0], path) == 3, "another process is refused while the lock is held");

  Check(owner.Unlock(), "Unlock() releases the lock");
  Check(!owner.IsLocked(), "IsLocked() after Unlock()");
  Check(!owner.Unlock(), "Unlock() twice returns false");

  // The lock is available again, and the blocking form acquires it.
  Check(RunChild(argv[0], path) == 0, "another process acquires the lock after Unlock()");
  Check(contender.Lock(), "Lock() acquires a released lock");
  Check(!owner.TryLock(), "the previous holder is refused while another object holds the lock");

  // Blocking Lock() waits for the current holder on another thread.
  std::atomic<bool> acquired{false};
  std::thread waiter([&] {
    FileLock late(path);
    acquired = late.Lock();
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  Check(!acquired.load(), "Lock() blocks while another holder has the lock");
  Check(contender.Unlock(), "the holder releases for the waiting thread");
  waiter.join();
  Check(acquired.load(), "the blocked Lock() succeeded after the holder released");

  // Destruction releases the lock.
  {
    FileLock scoped(path);
    Check(scoped.TryLock(), "scoped FileLock acquires the lock");
  }
  Check(owner.TryLock(), "the lock is free after the holder was destroyed");
  owner.Unlock();

  // A path that cannot be opened fails cleanly.
  FileLock bad((dir / "missing-dir" / "x.lock").string());
  Check(!bad.TryLock(), "an unopenable path fails without locking");
  Check(!bad.IsLocked(), "an unopenable path leaves the lock idle");
  FileLock empty("");
  Check(!empty.Lock(), "an empty path fails");

  std::filesystem::remove_all(dir);
  std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
