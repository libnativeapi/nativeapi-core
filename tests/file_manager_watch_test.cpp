#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "../src/file_manager.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

void WriteFile(const std::filesystem::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  out.flush();
}

struct EventCounter {
  std::mutex mutex;
  std::condition_variable cv;
  int count = 0;
  std::string last_path;

  void Record(const std::string& path) {
    {
      std::lock_guard<std::mutex> lock(mutex);
      ++count;
      last_path = path;
    }
    cv.notify_all();
  }

  int Count() {
    std::lock_guard<std::mutex> lock(mutex);
    return count;
  }

  bool WaitForIncrement(int previous, std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex);
    return cv.wait_for(lock, timeout, [&] { return count > previous; });
  }
};

}  // namespace

int main() {
  using nativeapi::FileManager;
  using nativeapi::FileWatchChangedEvent;
  using nativeapi::FileWatchId;

  auto& fm = FileManager::GetInstance();
  Check(FileManager::IsDirectoryWatchingSupported(),
        "FileManager::IsDirectoryWatchingSupported() is true on desktop");
  Check(fm.WatchDirectory("") == 0, "empty path is rejected");
  Check(fm.WatchDirectory(std::string("a\0b", 3)) == 0, "embedded NUL path is rejected");
  Check(!fm.UnwatchDirectory(0), "UnwatchDirectory(0) returns false");
  Check(!fm.IsWatchingDirectory(0), "IsWatchingDirectory(0) returns false");

  const auto root =
      std::filesystem::temp_directory_path() / "nativeapi_file_manager_watch_test_127";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  struct Cleanup {
    std::filesystem::path dir;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  } cleanup{root};

  const auto target = root / "theme";
  EventCounter counter;
  std::atomic<FileWatchId> expected_id{0};

  const size_t listener_id =
      fm.AddListener<FileWatchChangedEvent>([&](const FileWatchChangedEvent& ev) {
        if (ev.GetWatchId() == expected_id.load(std::memory_order_acquire)) {
          counter.Record(ev.GetPath());
        }
      });

  // 1. Watch a path that does NOT exist yet.
  const FileWatchId watch_id = fm.WatchDirectory(target.string());
  expected_id.store(watch_id, std::memory_order_release);
  Check(watch_id != 0, "WatchDirectory succeeds for temporarily non-existent path");
  Check(fm.IsWatchingDirectory(watch_id), "IsWatchingDirectory returns true while active");

  // Give the OS stream a moment to attach before mutating.
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  // 2. Create the directory and write a file inside it.
  {
    const int before = counter.Count();
    std::filesystem::create_directories(target);
    WriteFile(target / "colors.toml", "accent = \"#111111\"\n");
    Check(counter.WaitForIncrement(before, std::chrono::milliseconds(3000)),
          "creating previously non-existent directory and writing file delivers event");
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(120));

  // 3. In-place file modification.
  {
    const int before = counter.Count();
    WriteFile(target / "colors.toml", "accent = \"#222222\"\n");
    Check(counter.WaitForIncrement(before, std::chrono::milliseconds(3000)),
          "in-place file modification delivers event");
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(120));

  // 4. File rename inside the watched directory.
  {
    const int before = counter.Count();
    std::filesystem::rename(target / "colors.toml", target / "palette.toml");
    Check(counter.WaitForIncrement(before, std::chrono::milliseconds(3000)),
          "file rename inside directory delivers event");
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(120));

  // 5. Atomic replacement of the entire directory, followed by a write inside the new directory.
  {
    const auto staging = root / "theme.staging";
    const auto backup = root / "theme.old";
    std::filesystem::create_directories(staging);
    WriteFile(staging / "palette.toml", "accent = \"#333333\"\n");

    const int before_swap = counter.Count();
    std::filesystem::rename(target, backup);
    std::filesystem::rename(staging, target);
    std::filesystem::remove_all(backup);
    Check(counter.WaitForIncrement(before_swap, std::chrono::milliseconds(3000)),
          "atomic directory replacement delivers event");

    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    const int before_post_swap = counter.Count();
    WriteFile(target / "palette.toml", "accent = \"#444444\"\n");
    Check(counter.WaitForIncrement(before_post_swap, std::chrono::milliseconds(3000)),
          "subsequent write after atomic directory replacement still delivers event");
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(120));

  // 6. Delete entire directory, recreate it, and write a file inside it.
  {
    std::filesystem::remove_all(target);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    const int before_recreate = counter.Count();
    std::filesystem::create_directories(target);
    WriteFile(target / "reborn.toml", "accent = \"#555555\"\n");
    Check(counter.WaitForIncrement(before_recreate, std::chrono::milliseconds(3000)),
          "delete-and-recreate followed by write delivers event");
  }

  // 7. Stop watching: guarantees no further events are delivered.
  Check(fm.UnwatchDirectory(watch_id), "UnwatchDirectory returns true for active watch");
  Check(!fm.IsWatchingDirectory(watch_id), "IsWatchingDirectory returns false after unwatch");
  Check(!fm.UnwatchDirectory(watch_id), "second UnwatchDirectory returns false");

  const int count_after_stop = counter.Count();
  WriteFile(target / "after_stop.toml", "accent = \"#666666\"\n");
  std::this_thread::sleep_for(std::chrono::milliseconds(250));
  Check(counter.Count() == count_after_stop,
        "no events are delivered after UnwatchDirectory returns");

  fm.RemoveListener(listener_id);

  if (g_failures == 0) {
    std::cout << "file_manager_watch_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
