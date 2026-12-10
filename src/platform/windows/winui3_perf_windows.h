#pragma once

// Zero-overhead, env-gated WinUI 3 performance tracer for Windows.
// Enabled only when NATIVEAPI_WINUI3_PERF_TRACE=<csv-path> is set at startup.
// Internal to core/src/platform/windows/; never exposed in public headers.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace nativeapi::winui3_perf {

// Trivially destructible flag guarding against static destruction order fiasco
// (e.g. Application::~Application() tearing down views after Logger::~Logger()).
inline std::atomic<bool> g_logger_destroyed{false};

struct Row {
  double timestamp_ms;
  const char* event;
  double duration_us;
  int64_t count;
  int64_t live_xaml_views;
  int64_t live_drop_shadows;
  int64_t live_writeable_bitmaps;
  int64_t live_root_islands;
};

class Logger {
 public:
  static Logger& Instance() {
    static Logger instance;
    return instance;
  }

  bool Enabled() const noexcept { return enabled_; }

  int64_t NowTicks() const noexcept {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
  }

  double TicksToUs(int64_t delta_ticks) const noexcept {
    if (freq_ <= 0) return 0.0;
    return static_cast<double>(delta_ticks) * 1000000.0 / static_cast<double>(freq_);
  }

  double TimestampMs(int64_t ticks) const noexcept {
    if (freq_ <= 0) return 0.0;
    return static_cast<double>(ticks - start_ticks_) * 1000.0 / static_cast<double>(freq_);
  }

  void RecordAt(int64_t end_ticks, const char* event, double duration_us, int64_t count) {
    if (!enabled_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    buffer_.push_back(Row{
        TimestampMs(end_ticks),
        event,
        duration_us,
        count,
        live_xaml_views_.load(std::memory_order_relaxed),
        live_drop_shadows_.load(std::memory_order_relaxed),
        live_writeable_bitmaps_.load(std::memory_order_relaxed),
        live_root_islands_.load(std::memory_order_relaxed),
    });
    if (buffer_.size() >= 200) {
      FlushLocked();
    }
  }

  void Flush() {
    if (!enabled_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    FlushLocked();
  }

  std::atomic<int64_t> live_xaml_views_{0};
  std::atomic<int64_t> live_drop_shadows_{0};
  std::atomic<int64_t> live_writeable_bitmaps_{0};
  std::atomic<int64_t> live_root_islands_{0};
  std::atomic<int64_t> pending_mark_dirty_{0};

 private:
  Logger() {
    wchar_t path[32768];
    const DWORD len = GetEnvironmentVariableW(L"NATIVEAPI_WINUI3_PERF_TRACE", path, 32768);
    if (len == 0 || len >= 32768) {
      return;
    }
    LARGE_INTEGER f{};
    QueryPerformanceFrequency(&f);
    freq_ = f.QuadPart;
    LARGE_INTEGER start{};
    QueryPerformanceCounter(&start);
    start_ticks_ = start.QuadPart;

    if (_wfopen_s(&file_, path, L"wb") != 0 || !file_) {
      file_ = nullptr;
      return;
    }
    std::fprintf(file_,
                 "timestamp_ms,event,duration_us,count,live_xaml_views,live_drop_shadows,"
                 "live_writeable_bitmaps,live_root_islands\n");
    std::fflush(file_);
    buffer_.reserve(256);
    enabled_ = true;
  }

  ~Logger() {
    g_logger_destroyed.store(true, std::memory_order_release);
    enabled_ = false;
    std::lock_guard<std::mutex> lock(mutex_);
    FlushLocked();
    if (file_) {
      std::fclose(file_);
      file_ = nullptr;
    }
  }

  void FlushLocked() {
    if (!file_ || buffer_.empty()) return;
    for (const auto& r : buffer_) {
      std::fprintf(file_, "%.3f,%s,%.2f,%lld,%lld,%lld,%lld,%lld\n",
                   r.timestamp_ms, r.event ? r.event : "", r.duration_us,
                   static_cast<long long>(r.count),
                   static_cast<long long>(r.live_xaml_views),
                   static_cast<long long>(r.live_drop_shadows),
                   static_cast<long long>(r.live_writeable_bitmaps),
                   static_cast<long long>(r.live_root_islands));
    }
    std::fflush(file_);
    buffer_.clear();
  }

  bool enabled_ = false;
  int64_t freq_ = 1;
  int64_t start_ticks_ = 0;
  std::FILE* file_ = nullptr;
  std::mutex mutex_;
  std::vector<Row> buffer_;
};

inline bool Enabled() noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return false;
  return Logger::Instance().Enabled();
}

inline int64_t NowTicks() noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return 0;
  return Logger::Instance().NowTicks();
}

inline void RecordSince(int64_t start_ticks, const char* event, int64_t count = 1) {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (!log.Enabled()) return;
  const int64_t end_ticks = log.NowTicks();
  log.RecordAt(end_ticks, event, log.TicksToUs(end_ticks - start_ticks), count);
}

inline void AddXamlView(int64_t delta) noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (log.Enabled()) log.live_xaml_views_.fetch_add(delta, std::memory_order_relaxed);
}

inline void AddRootIsland(int64_t delta) noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (log.Enabled()) log.live_root_islands_.fetch_add(delta, std::memory_order_relaxed);
}

inline void AddDropShadow(int64_t delta) noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (log.Enabled()) log.live_drop_shadows_.fetch_add(delta, std::memory_order_relaxed);
}

inline void AddWriteableBitmap(int64_t delta) noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (log.Enabled()) log.live_writeable_bitmaps_.fetch_add(delta, std::memory_order_relaxed);
}

inline void AddMarkDirty(int64_t delta) noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  auto& log = Logger::Instance();
  if (log.Enabled()) log.pending_mark_dirty_.fetch_add(delta, std::memory_order_relaxed);
}

inline int64_t ConsumeMarkDirty() noexcept {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return 0;
  auto& log = Logger::Instance();
  if (!log.Enabled()) return 0;
  return log.pending_mark_dirty_.exchange(0, std::memory_order_relaxed);
}

inline void Flush() {
  if (g_logger_destroyed.load(std::memory_order_acquire)) return;
  Logger::Instance().Flush();
}

}  // namespace nativeapi::winui3_perf
