// clang-format off
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
// gdiplus.h spells min / max unqualified and breaks under NOMINMAX without these.
using std::max;
using std::min;
#include <gdiplus.h>
#include <shobjidl.h>
// clang-format on

#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../window_taskbar_impl.h"
#include "dpi_utils_windows.h"
#include "string_utils_windows.h"
#include "ui_thread_windows.h"
#include "window_taskbar_windows.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef WM_DWMSENDICONICTHUMBNAIL
#define WM_DWMSENDICONICTHUMBNAIL 0x0323
#endif
#ifndef WM_DWMSENDICONICLIVEPREVIEWBITMAP
#define WM_DWMSENDICONICLIVEPREVIEWBITMAP 0x0326
#endif

namespace nativeapi {

// Defined in image_windows.cpp.
HICON ImageToHICON(const Image* image, int width, int height);

namespace {

constexpr size_t kMaxThumbnailButtons = 7;
constexpr UINT kThumbButtonBaseId = 0xD400;
constexpr UINT_PTR kTaskbarSubclassId = 0x4E415442;  // 'NATB'
constexpr ULONGLONG kProgressScale = 10000;

UINT GetTaskbarButtonCreatedMessage() {
  static const UINT msg = RegisterWindowMessageW(L"TaskbarButtonCreated");
  return msg;
}

int SmallIconSizeForWindow(HWND hwnd) {
  using GetSystemMetricsForDpiFn = int(WINAPI*)(int, UINT);
  using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
  static const auto get_metrics_for_dpi = reinterpret_cast<GetSystemMetricsForDpiFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetSystemMetricsForDpi"));
  static const auto get_dpi_for_window = reinterpret_cast<GetDpiForWindowFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
  if (get_metrics_for_dpi && get_dpi_for_window && hwnd) {
    const UINT dpi = get_dpi_for_window(hwnd);
    if (dpi > 0) {
      const int size = get_metrics_for_dpi(SM_CXSMICON, dpi);
      if (size > 0) {
        return size;
      }
    }
  }
  const double scale = hwnd ? GetScaleFactorForWindow(hwnd) : 1.0;
  return (std::max)(16, static_cast<int>(std::lround(16.0 * scale)));
}

TBPFLAG ToWin32ProgressFlag(TaskbarProgressState state) {
  switch (state) {
    case TaskbarProgressState::None:
      return TBPF_NOPROGRESS;
    case TaskbarProgressState::Indeterminate:
      return TBPF_INDETERMINATE;
    case TaskbarProgressState::Normal:
      return TBPF_NORMAL;
    case TaskbarProgressState::Paused:
      return TBPF_PAUSED;
    case TaskbarProgressState::Error:
      return TBPF_ERROR;
  }
  return TBPF_NOPROGRESS;
}

void CopyTruncatedTooltip(WCHAR (&dest)[260], const std::wstring& src) {
  size_t len = (std::min)(src.size(), static_cast<size_t>(259));
  if (len == 259 && len < src.size() && IS_HIGH_SURROGATE(src[len - 1])) {
    --len;
  }
  if (len > 0) {
    wmemcpy(dest, src.data(), len);
  }
  dest[len] = L'\0';
}

// Creates a 32bpp top-down DIB section initialized to zero (transparent).
HBITMAP CreateTopDownDib(int width, int height, void** out_bits) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;  // Negative height = top-down DIB.
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  HBITMAP hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!hbmp || !bits) {
    if (hbmp) {
      DeleteObject(hbmp);
    }
    return nullptr;
  }
  if (out_bits) {
    *out_bits = bits;
  }
  return hbmp;
}

std::unique_ptr<Gdiplus::Bitmap> CloneImageBitmap(const Image* image) {
  if (!image) {
    return nullptr;
  }
  auto* source = static_cast<Gdiplus::Bitmap*>(image->GetNativeObject());
  if (!source || source->GetLastStatus() != Gdiplus::Ok) {
    return nullptr;
  }
  const UINT w = source->GetWidth();
  const UINT h = source->GetHeight();
  if (w == 0 || h == 0) {
    return nullptr;
  }
  auto copy = std::make_unique<Gdiplus::Bitmap>(static_cast<INT>(w), static_cast<INT>(h),
                                                PixelFormat32bppARGB);
  if (copy->GetLastStatus() != Gdiplus::Ok) {
    return nullptr;
  }
  Gdiplus::Graphics g(copy.get());
  g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
  if (g.DrawImage(source, 0, 0, static_cast<INT>(w), static_cast<INT>(h)) != Gdiplus::Ok) {
    return nullptr;
  }
  return copy;
}

// Renders the thumbnail onto a 32bpp DIB over an opaque black background so DWM
// always receives valid alpha instead of compositing transparent pixels.
HBITMAP RenderThumbnailToDib(Gdiplus::Bitmap* bitmap, int width, int height) {
  if (!bitmap || width <= 0 || height <= 0) {
    return nullptr;
  }
  void* bits = nullptr;
  HBITMAP hbmp = CreateTopDownDib(width, height, &bits);
  if (!hbmp) {
    return nullptr;
  }
  {
    Gdiplus::Bitmap canvas(width, height, width * 4, PixelFormat32bppARGB,
                           static_cast<BYTE*>(bits));
    Gdiplus::Graphics g(&canvas);
    g.Clear(Gdiplus::Color(255, 0, 0, 0));
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.DrawImage(bitmap, 0, 0, width, height);
  }
  GdiFlush();
  return hbmp;
}

// Fallback Aero Peek live preview when the window is minimized or live capture
// fails: draws the custom thumbnail centered on an opaque dark backdrop.
HBITMAP ComposeCoverPreviewDib(Gdiplus::Bitmap* bitmap, int width, int height) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  void* bits = nullptr;
  HBITMAP hbmp = CreateTopDownDib(width, height, &bits);
  if (!hbmp) {
    return nullptr;
  }
  {
    Gdiplus::Bitmap canvas(width, height, width * 4, PixelFormat32bppARGB,
                           static_cast<BYTE*>(bits));
    Gdiplus::Graphics g(&canvas);
    g.Clear(Gdiplus::Color(255, 32, 32, 32));
    if (bitmap) {
      g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
      const float img_w = static_cast<float>(bitmap->GetWidth());
      const float img_h = static_cast<float>(bitmap->GetHeight());
      if (img_w > 0.0f && img_h > 0.0f) {
        const float box = static_cast<float>((std::min)(width, height)) * 0.4f;
        const float scale = (std::min)(box / img_w, box / img_h);
        const int dw = (std::max)(1, static_cast<int>(img_w * scale));
        const int dh = (std::max)(1, static_cast<int>(img_h * scale));
        g.DrawImage(bitmap, (width - dw) / 2, (height - dh) / 2, dw, dh);
      }
    }
  }
  GdiFlush();
  return hbmp;
}

// Normalizes alpha on PrintWindow captures; returns false if the entire buffer
// is zeroed (nothing was captured).
bool NormalizeCapturedAlpha(void* bits, int width, int height) {
  auto* pixels = static_cast<BYTE*>(bits);
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);

  bool has_alpha = false;
  bool has_color = false;
  for (size_t i = 0; i < count; ++i) {
    const BYTE* px = pixels + i * 4;
    if (px[3] != 0) {
      has_alpha = true;
      break;
    }
    if (!has_color && (px[0] | px[1] | px[2]) != 0) {
      has_color = true;
    }
  }
  if (has_alpha) {
    return true;
  }
  if (!has_color) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    pixels[i * 4 + 3] = 255;
  }
  return true;
}

// Captures the live window contents into a 32bpp top-down DIB cropped to DWM's
// visible extended frame bounds so invisible resize borders are excluded.
HBITMAP CaptureWindowToDib(HWND hwnd) {
  RECT win_rect{};
  if (!GetWindowRect(hwnd, &win_rect)) {
    return nullptr;
  }
  const int full_w = win_rect.right - win_rect.left;
  const int full_h = win_rect.bottom - win_rect.top;
  if (full_w <= 0 || full_h <= 0) {
    return nullptr;
  }

  int crop_x = 0;
  int crop_y = 0;
  int crop_w = full_w;
  int crop_h = full_h;
  RECT frame_rect{};
  if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame_rect,
                                      sizeof(frame_rect)))) {
    const int x = frame_rect.left - win_rect.left;
    const int y = frame_rect.top - win_rect.top;
    const int w = frame_rect.right - frame_rect.left;
    const int h = frame_rect.bottom - frame_rect.top;
    if (x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= full_w && y + h <= full_h) {
      crop_x = x;
      crop_y = y;
      crop_w = w;
      crop_h = h;
    }
  }

  HDC screen_dc = GetDC(nullptr);
  if (!screen_dc) {
    return nullptr;
  }
  HDC mem_dc = CreateCompatibleDC(screen_dc);
  ReleaseDC(nullptr, screen_dc);
  if (!mem_dc) {
    return nullptr;
  }

  void* full_bits = nullptr;
  HBITMAP full_bmp = CreateTopDownDib(full_w, full_h, &full_bits);
  if (!full_bmp) {
    DeleteDC(mem_dc);
    return nullptr;
  }

  HGDIOBJ old_obj = SelectObject(mem_dc, full_bmp);
  // PW_RENDERFULLCONTENT captures hardware-accelerated / DWM-composed content
  // (such as Flutter ANGLE/D3D surfaces) instead of a blank GDI buffer.
  const BOOL captured = PrintWindow(hwnd, mem_dc, PW_RENDERFULLCONTENT);
  SelectObject(mem_dc, old_obj);
  DeleteDC(mem_dc);
  GdiFlush();

  if (!captured || !NormalizeCapturedAlpha(full_bits, full_w, full_h)) {
    DeleteObject(full_bmp);
    return nullptr;
  }

  if (crop_w == full_w && crop_h == full_h) {
    return full_bmp;
  }

  void* crop_bits = nullptr;
  HBITMAP crop_bmp = CreateTopDownDib(crop_w, crop_h, &crop_bits);
  if (!crop_bmp) {
    return full_bmp;
  }

  // Row-wise copy preserves the 32bpp alpha channel reliably (unlike BitBlt).
  const BYTE* src =
      static_cast<const BYTE*>(full_bits) +
      (static_cast<size_t>(crop_y) * static_cast<size_t>(full_w) + static_cast<size_t>(crop_x)) * 4;
  BYTE* dst = static_cast<BYTE*>(crop_bits);
  for (int row = 0; row < crop_h; ++row) {
    std::memcpy(dst, src, static_cast<size_t>(crop_w) * 4);
    src += static_cast<size_t>(full_w) * 4;
    dst += static_cast<size_t>(crop_w) * 4;
  }

  DeleteObject(full_bmp);
  return crop_bmp;
}

template <typename Work>
bool RunOnWindowThread(HWND hwnd, Work work) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  const DWORD thread_id = GetWindowThreadProcessId(hwnd, nullptr);
  if (thread_id == 0) {
    return false;
  }
  if (thread_id == GetCurrentThreadId()) {
    return work();
  }
  struct SyncState {
    std::mutex mutex;
    std::condition_variable ready;
    bool done = false;
    bool result = false;
  };
  auto sync = std::make_shared<SyncState>();
  if (!detail::PostToThread(thread_id, [sync, work = std::move(work)]() mutable {
        const bool ok = work();
        {
          std::lock_guard<std::mutex> lock(sync->mutex);
          sync->result = ok;
          sync->done = true;
        }
        sync->ready.notify_one();
      })) {
    return false;
  }
  std::unique_lock<std::mutex> lock(sync->mutex);
  sync->ready.wait_for(lock, std::chrono::seconds(5), [&] { return sync->done; });
  return sync->done && sync->result;
}

struct TaskbarHooks {
  TaskbarThumbnailButtonSnapshot (*snapshot)(TaskbarThumbnailButton&) = nullptr;
  bool (*try_attach)(TaskbarThumbnailButton&, void*, std::function<void()>) = nullptr;
  void (*detach)(TaskbarThumbnailButton&, void*) = nullptr;
  void (*emit_button_clicked)(const std::shared_ptr<TaskbarThumbnailButton>&,
                              TaskbarThumbnailButtonId) = nullptr;
  void (*emit_taskbar_clicked)(const std::shared_ptr<WindowTaskbar>&,
                               TaskbarThumbnailButtonId) = nullptr;
};

TaskbarHooks& Hooks() {
  static TaskbarHooks hooks;
  return hooks;
}

class TaskbarState;

std::mutex& StateRegistryMutex() {
  static std::mutex mutex;
  return mutex;
}

std::unordered_map<HWND, std::shared_ptr<TaskbarState>>& StateRegistry() {
  static std::unordered_map<HWND, std::shared_ptr<TaskbarState>> registry;
  return registry;
}

// Per-HWND shared taskbar controller. All wrappers of the same native HWND
// share one TaskbarState, and Application::SetProgressBar/SetBadgeLabel also
// route through it so state survives taskbar recreation without conflict.
class TaskbarState : public std::enable_shared_from_this<TaskbarState> {
 public:
  explicit TaskbarState(HWND target) : hwnd_(target) {}

  ~TaskbarState() {
    DestroyOwnedIcons();
    ReleaseComOnCurrentThread();
  }

  HWND hwnd() const { return hwnd_; }

  bool IsAlive() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return alive_ && IsWindow(hwnd_);
  }

  void RegisterWrapper(const std::shared_ptr<WindowTaskbar>& wrapper) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!alive_) {
      return;
    }
    wrappers_.erase(
        std::remove_if(wrappers_.begin(), wrappers_.end(),
                       [](const std::weak_ptr<WindowTaskbar>& w) { return w.expired(); }),
        wrappers_.end());
    wrappers_.push_back(wrapper);
  }

  void EnsureSubclassInstalled() {
    auto self = shared_from_this();
    RunOnWindowThread(hwnd_, [self] {
      self->InstallSubclassOnWindowThread();
      return true;
    });
  }

  bool SetProgressState(TaskbarProgressState state) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, state] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      double progress = 0.0;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->progress_state_ = state;
        progress = self->progress_value_;
      }
      return self->ApplyProgressOnWindowThread(state, progress);
    });
  }

  TaskbarProgressState GetProgressState() const {
    if (!IsAlive()) {
      return TaskbarProgressState::None;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return progress_state_;
  }

  bool SetProgressValue(double progress) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, progress] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      TaskbarProgressState state = TaskbarProgressState::Normal;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->progress_value_ = progress;
        if (self->progress_state_ == TaskbarProgressState::None ||
            self->progress_state_ == TaskbarProgressState::Indeterminate) {
          self->progress_state_ = TaskbarProgressState::Normal;
        }
        state = self->progress_state_;
      }
      return self->ApplyProgressOnWindowThread(state, progress);
    });
  }

  double GetProgressValue() const {
    if (!IsAlive()) {
      return 0.0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return progress_value_;
  }

  bool ApplyFromApplicationProgress(double progress) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, progress] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      TaskbarProgressState state = TaskbarProgressState::None;
      double value = 0.0;
      if (progress < 0.0) {
        state = TaskbarProgressState::None;
        value = 0.0;
      } else if (progress > 1.0) {
        state = TaskbarProgressState::Indeterminate;
        value = 0.0;
      } else {
        state = TaskbarProgressState::Normal;
        value = progress;
      }
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->progress_state_ = state;
        self->progress_value_ = value;
      }
      return self->ApplyProgressOnWindowThread(state, value);
    });
  }

  bool SetOverlayIcon(std::shared_ptr<Image> icon, const std::string& description) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, icon = std::move(icon), description]() mutable {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      HICON hicon = nullptr;
      std::wstring wdesc;
      if (icon) {
        const int size = SmallIconSizeForWindow(self->hwnd_);
        hicon = ImageToHICON(icon.get(), size, size);
        if (!hicon) {
          return false;
        }
        wdesc = StringToWString(description);
      }
      if (!self->ApplyOverlayIconOnWindowThread(hicon, wdesc)) {
        if (hicon) {
          DestroyIcon(hicon);
        }
        return false;
      }
      HICON old_icon = nullptr;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        old_icon = self->overlay_hicon_;
        self->overlay_hicon_ = hicon;
        self->overlay_image_ = std::move(icon);
        self->overlay_description_ = self->overlay_image_ ? description : std::string();
        self->overlay_wdescription_ = std::move(wdesc);
      }
      if (old_icon) {
        DestroyIcon(old_icon);
      }
      return true;
    });
  }

  bool ApplyFromApplicationOverlayIcon(HICON owned_icon, const std::wstring& description) {
    auto self = shared_from_this();
    const bool ok = RunOnWindowThread(hwnd_, [self, owned_icon, description] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      if (!self->ApplyOverlayIconOnWindowThread(owned_icon, description)) {
        return false;
      }
      HICON old_icon = nullptr;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        old_icon = self->overlay_hicon_;
        self->overlay_hicon_ = owned_icon;
        self->overlay_image_.reset();
        self->overlay_description_.clear();
        self->overlay_wdescription_ = description;
      }
      if (old_icon) {
        DestroyIcon(old_icon);
      }
      return true;
    });
    if (!ok && owned_icon) {
      DestroyIcon(owned_icon);
    }
    return ok;
  }

  std::shared_ptr<Image> GetOverlayIcon() const {
    if (!IsAlive()) {
      return nullptr;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return overlay_image_;
  }

  std::string GetOverlayIconDescription() const {
    if (!IsAlive()) {
      return {};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return overlay_description_;
  }

  bool SetThumbnail(std::shared_ptr<Image> thumbnail) {
    if (!thumbnail) {
      return ResetThumbnail();
    }
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, thumbnail = std::move(thumbnail)]() mutable {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      auto cloned = CloneImageBitmap(thumbnail.get());
      if (!cloned) {
        return false;
      }
      BOOL enable = TRUE;
      const HRESULT hr_force = DwmSetWindowAttribute(
          self->hwnd_, DWMWA_FORCE_ICONIC_REPRESENTATION, &enable, sizeof(enable));
      const HRESULT hr_has =
          SUCCEEDED(hr_force)
              ? DwmSetWindowAttribute(self->hwnd_, DWMWA_HAS_ICONIC_BITMAP, &enable, sizeof(enable))
              : hr_force;
      if (FAILED(hr_force) || FAILED(hr_has)) {
        if (!self->custom_thumbnail_active_ && SUCCEEDED(hr_force)) {
          BOOL disable = FALSE;
          DwmSetWindowAttribute(self->hwnd_, DWMWA_FORCE_ICONIC_REPRESENTATION, &disable,
                                sizeof(disable));
        }
        return false;
      }
      self->thumbnail_bitmap_ = std::move(cloned);
      self->custom_thumbnail_active_ = true;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->thumbnail_image_ = std::move(thumbnail);
      }
      DwmInvalidateIconicBitmaps(self->hwnd_);
      return true;
    });
  }

  std::shared_ptr<Image> GetThumbnail() const {
    if (!IsAlive()) {
      return nullptr;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return thumbnail_image_;
  }

  bool ResetThumbnail() {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      self->custom_thumbnail_active_ = false;
      self->thumbnail_bitmap_.reset();
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->thumbnail_image_.reset();
      }
      BOOL disable = FALSE;
      DwmSetWindowAttribute(self->hwnd_, DWMWA_FORCE_ICONIC_REPRESENTATION, &disable,
                            sizeof(disable));
      DwmSetWindowAttribute(self->hwnd_, DWMWA_HAS_ICONIC_BITMAP, &disable, sizeof(disable));
      DwmInvalidateIconicBitmaps(self->hwnd_);
      return true;
    });
  }

  bool InsertThumbnailButton(size_t index, std::shared_ptr<TaskbarThumbnailButton> button,
                             bool append) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, index, button = std::move(button), append]() mutable {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      if (!Hooks().try_attach) {
        return false;
      }
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (self->buttons_.size() >= kMaxThumbnailButtons) {
          return false;
        }
        const size_t target_index = append ? self->buttons_.size() : index;
        if (target_index > self->buttons_.size()) {
          return false;
        }
        std::weak_ptr<TaskbarState> weak_self = self;
        if (!Hooks().try_attach(*button, self.get(), [weak_self] {
              if (auto locked = weak_self.lock()) {
                locked->OnButtonPropertyChanged();
              }
            })) {
          return false;
        }
        self->buttons_.insert(self->buttons_.begin() + static_cast<ptrdiff_t>(target_index),
                              std::move(button));
      }
      return self->SyncThumbnailToolbarOnWindowThread();
    });
  }

  bool RemoveThumbnailButton(const std::shared_ptr<TaskbarThumbnailButton>& button) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, button] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      std::shared_ptr<TaskbarThumbnailButton> removed;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        auto it = std::find(self->buttons_.begin(), self->buttons_.end(), button);
        if (it == self->buttons_.end()) {
          return false;
        }
        removed = std::move(*it);
        self->buttons_.erase(it);
      }
      if (removed && Hooks().detach) {
        Hooks().detach(*removed, self.get());
      }
      self->SyncThumbnailToolbarOnWindowThread();
      return true;
    });
  }

  bool RemoveThumbnailButtonById(TaskbarThumbnailButtonId button_id) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, button_id] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      std::shared_ptr<TaskbarThumbnailButton> removed;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        auto it = std::find_if(self->buttons_.begin(), self->buttons_.end(),
                               [button_id](const std::shared_ptr<TaskbarThumbnailButton>& b) {
                                 return b && b->GetId() == button_id;
                               });
        if (it == self->buttons_.end()) {
          return false;
        }
        removed = std::move(*it);
        self->buttons_.erase(it);
      }
      if (removed && Hooks().detach) {
        Hooks().detach(*removed, self.get());
      }
      self->SyncThumbnailToolbarOnWindowThread();
      return true;
    });
  }

  bool RemoveThumbnailButtonAt(size_t index) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, index] {
      if (!self->EnsureReadyOnWindowThread()) {
        return false;
      }
      std::shared_ptr<TaskbarThumbnailButton> removed;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (index >= self->buttons_.size()) {
          return false;
        }
        removed = std::move(self->buttons_[index]);
        self->buttons_.erase(self->buttons_.begin() + static_cast<ptrdiff_t>(index));
      }
      if (removed && Hooks().detach) {
        Hooks().detach(*removed, self.get());
      }
      self->SyncThumbnailToolbarOnWindowThread();
      return true;
    });
  }

  void ClearThumbnailButtons() {
    auto self = shared_from_this();
    RunOnWindowThread(hwnd_, [self] {
      if (!self->IsAlive()) {
        return false;
      }
      std::vector<std::shared_ptr<TaskbarThumbnailButton>> removed;
      {
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (self->buttons_.empty()) {
          return true;
        }
        removed.swap(self->buttons_);
      }
      for (const auto& button : removed) {
        if (button && Hooks().detach) {
          Hooks().detach(*button, self.get());
        }
      }
      self->SyncThumbnailToolbarOnWindowThread();
      return true;
    });
  }

  size_t GetThumbnailButtonCount() const {
    if (!IsAlive()) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return buttons_.size();
  }

  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonAt(size_t index) const {
    if (!IsAlive()) {
      return nullptr;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return index < buttons_.size() ? buttons_[index] : nullptr;
  }

  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonById(
      TaskbarThumbnailButtonId button_id) const {
    if (!IsAlive()) {
      return nullptr;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& button : buttons_) {
      if (button && button->GetId() == button_id) {
        return button;
      }
    }
    return nullptr;
  }

  std::vector<std::shared_ptr<TaskbarThumbnailButton>> GetAllThumbnailButtons() const {
    if (!IsAlive()) {
      return {};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return buttons_;
  }

  bool StartFlashing(const TaskbarFlashOptions& options) {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self, options] {
      if (!self->IsAlive()) {
        return false;
      }
      if (options.count > 0 && options.stop_on_foreground &&
          GetForegroundWindow() == self->hwnd_) {
        return true;
      }
      DWORD flags = FLASHW_ALL;
      switch (options.target) {
        case TaskbarFlashTarget::All:
          flags = FLASHW_ALL;
          break;
        case TaskbarFlashTarget::Caption:
          flags = FLASHW_CAPTION;
          break;
        case TaskbarFlashTarget::Taskbar:
          flags = FLASHW_TRAY;
          break;
      }
      if (options.count == 0) {
        flags |= options.stop_on_foreground ? FLASHW_TIMERNOFG : FLASHW_TIMER;
      }
      FLASHWINFO info{};
      info.cbSize = sizeof(info);
      info.hwnd = self->hwnd_;
      info.dwFlags = flags;
      info.uCount = static_cast<UINT>(options.count);
      info.dwTimeout = static_cast<DWORD>(options.timeout_ms);
      // FlashWindowEx returns the previous active state, not success/failure.
      ::FlashWindowEx(&info);
      return true;
    });
  }

  bool StopFlashing() {
    auto self = shared_from_this();
    return RunOnWindowThread(hwnd_, [self] {
      if (!self->IsAlive()) {
        return false;
      }
      FLASHWINFO info{};
      info.cbSize = sizeof(info);
      info.hwnd = self->hwnd_;
      info.dwFlags = FLASHW_STOP;
      info.uCount = 0;
      info.dwTimeout = 0;
      ::FlashWindowEx(&info);
      return true;
    });
  }

 private:
  void OnButtonPropertyChanged() {
    auto self = shared_from_this();
    RunOnWindowThread(hwnd_, [self] {
      if (!self->IsAlive()) {
        return false;
      }
      return self->SyncThumbnailToolbarOnWindowThread();
    });
  }

  void InstallSubclassOnWindowThread() {
    if (subclass_installed_ || !IsWindow(hwnd_)) {
      return;
    }
    if (SetWindowSubclass(hwnd_, SubclassProc, kTaskbarSubclassId,
                          reinterpret_cast<DWORD_PTR>(this))) {
      subclass_installed_ = true;
      // Allow Explorer's taskbar button notifications, toolbar clicks, and DWM
      // iconic thumbnail requests even when this process runs elevated (UIPI).
      ChangeWindowMessageFilterEx(hwnd_, GetTaskbarButtonCreatedMessage(), MSGFLT_ALLOW, nullptr);
      ChangeWindowMessageFilterEx(hwnd_, WM_COMMAND, MSGFLT_ALLOW, nullptr);
      ChangeWindowMessageFilterEx(hwnd_, WM_DWMSENDICONICTHUMBNAIL, MSGFLT_ALLOW, nullptr);
      ChangeWindowMessageFilterEx(hwnd_, WM_DWMSENDICONICLIVEPREVIEWBITMAP, MSGFLT_ALLOW, nullptr);
    }
  }

  bool EnsureReadyOnWindowThread() {
    if (!IsAlive()) {
      return false;
    }
    InstallSubclassOnWindowThread();
    return EnsureTaskbarComOnWindowThread() != nullptr;
  }

  ITaskbarList3* EnsureTaskbarComOnWindowThread() {
    if (taskbar_) {
      return taskbar_;
    }
    const HRESULT com_hr =
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(com_hr)) {
      com_initialized_ = true;
    } else if (com_hr != RPC_E_CHANGED_MODE) {
      NATIVEAPI_LOG_ERROR("Window", "CoInitializeEx for taskbar failed, hr=0x"
                                        << std::hex << static_cast<unsigned long>(com_hr)
                                        << std::dec);
      return nullptr;
    }
    ITaskbarList3* list = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&list));
    if (FAILED(hr) || !list) {
      NATIVEAPI_LOG_ERROR("Window", "CoCreateInstance(CLSID_TaskbarList) failed, hr=0x"
                                        << std::hex << static_cast<unsigned long>(hr) << std::dec);
      if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
      }
      return nullptr;
    }
    hr = list->HrInit();
    if (FAILED(hr)) {
      NATIVEAPI_LOG_ERROR("Window", "ITaskbarList3::HrInit failed, hr=0x"
                                        << std::hex << static_cast<unsigned long>(hr) << std::dec);
      list->Release();
      if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
      }
      return nullptr;
    }
    taskbar_ = list;
    return taskbar_;
  }

  void ReleaseComOnCurrentThread() {
    if (taskbar_) {
      taskbar_->Release();
      taskbar_ = nullptr;
    }
    if (com_initialized_) {
      CoUninitialize();
      com_initialized_ = false;
    }
  }

  void DestroyOwnedIcons() {
    HICON overlay = nullptr;
    std::array<HICON, kMaxThumbnailButtons> slot_icons{};
    {
      std::lock_guard<std::mutex> lock(mutex_);
      overlay = overlay_hicon_;
      overlay_hicon_ = nullptr;
      slot_icons = slot_hicons_;
      slot_hicons_.fill(nullptr);
    }
    if (overlay) {
      DestroyIcon(overlay);
    }
    for (HICON icon : slot_icons) {
      if (icon) {
        DestroyIcon(icon);
      }
    }
  }

  bool ApplyProgressOnWindowThread(TaskbarProgressState state, double progress) {
    ITaskbarList3* list = EnsureTaskbarComOnWindowThread();
    if (!list) {
      return false;
    }
    HRESULT hr = S_OK;
    if (state == TaskbarProgressState::None || state == TaskbarProgressState::Indeterminate) {
      hr = list->SetProgressState(hwnd_, ToWin32ProgressFlag(state));
    } else {
      // SetProgressValue implicitly sets TBPF_NORMAL on Windows; apply value
      // first, then assert the requested state (Normal/Paused/Error) so Paused
      // and Error are never clobbered.
      const ULONGLONG completed =
          static_cast<ULONGLONG>(std::llround(progress * static_cast<double>(kProgressScale)));
      hr = list->SetProgressValue(hwnd_, completed, kProgressScale);
      if (SUCCEEDED(hr)) {
        hr = list->SetProgressState(hwnd_, ToWin32ProgressFlag(state));
      }
    }
    if (SUCCEEDED(hr)) {
      return true;
    }
    // Before a window is shown, Explorer may not have created its taskbar
    // button yet; the state is recorded and will be replayed on
    // TaskbarButtonCreated.
    return !IsWindowVisible(hwnd_);
  }

  bool ApplyOverlayIconOnWindowThread(HICON icon, const std::wstring& description) {
    ITaskbarList3* list = EnsureTaskbarComOnWindowThread();
    if (!list) {
      return false;
    }
    const LPCWSTR desc = (icon && !description.empty()) ? description.c_str() : nullptr;
    const HRESULT hr = list->SetOverlayIcon(hwnd_, icon, desc);
    return SUCCEEDED(hr) || !IsWindowVisible(hwnd_);
  }

  bool SyncThumbnailToolbarOnWindowThread() {
    ITaskbarList3* list = EnsureTaskbarComOnWindowThread();
    if (!list) {
      return false;
    }
    std::vector<TaskbarThumbnailButtonSnapshot> snapshots;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!thumbbar_initialized_ && buttons_.empty()) {
        return true;
      }
      snapshots.reserve(buttons_.size());
      for (const auto& button : buttons_) {
        if (button && Hooks().snapshot) {
          snapshots.push_back(Hooks().snapshot(*button));
        }
      }
    }

    const int icon_size = SmallIconSizeForWindow(hwnd_);
    std::array<THUMBBUTTON, kMaxThumbnailButtons> native_buttons{};
    std::array<HICON, kMaxThumbnailButtons> new_icons{};

    for (size_t i = 0; i < kMaxThumbnailButtons; ++i) {
      THUMBBUTTON& nb = native_buttons[i];
      nb.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
      nb.iId = kThumbButtonBaseId + static_cast<UINT>(i);
      nb.hIcon = nullptr;
      nb.szTip[0] = L'\0';

      if (i < snapshots.size()) {
        const auto& snap = snapshots[i];
        if (snap.icon) {
          new_icons[i] = ImageToHICON(snap.icon.get(), icon_size, icon_size);
          nb.hIcon = new_icons[i];
        }
        CopyTruncatedTooltip(nb.szTip, StringToWString(snap.tooltip));
        THUMBBUTTONFLAGS flags = snap.enabled ? THBF_ENABLED : THBF_DISABLED;
        if (!snap.visible) {
          flags = static_cast<THUMBBUTTONFLAGS>(flags | THBF_HIDDEN);
        }
        if (!snap.interactive) {
          flags = static_cast<THUMBBUTTONFLAGS>(flags | THBF_NONINTERACTIVE);
        }
        if (!snap.has_background) {
          flags = static_cast<THUMBBUTTONFLAGS>(flags | THBF_NOBACKGROUND);
        }
        if (snap.dismiss_on_click) {
          flags = static_cast<THUMBBUTTONFLAGS>(flags | THBF_DISMISSONCLICK);
        }
        nb.dwFlags = flags;
      } else {
        nb.dwFlags = static_cast<THUMBBUTTONFLAGS>(THBF_HIDDEN | THBF_NONINTERACTIVE);
      }
    }

    // The toolbar is created once per shell taskbar item; afterwards its
    // buttons can only be changed through ThumbBarUpdateButtons. Current
    // Windows 11 shells return S_OK from a second ThumbBarAddButtons while
    // leaving the existing toolbar untouched, so adding first on every sync
    // silently drops every later state change (icons / enabled flags).
    // Update first and fall back to ThumbBarAddButtons only when the toolbar
    // is gone, reported as E_INVALIDARG after the shell recreates the taskbar
    // item (restore from hide, Explorer restart); ReplayAllOnWindowThread
    // also resets the flag on TaskbarButtonCreated.
    HRESULT hr = S_OK;
    if (thumbbar_initialized_) {
      hr = list->ThumbBarUpdateButtons(hwnd_, static_cast<UINT>(kMaxThumbnailButtons),
                                       native_buttons.data());
      if (hr == E_INVALIDARG) {
        hr = list->ThumbBarAddButtons(hwnd_, static_cast<UINT>(kMaxThumbnailButtons),
                                      native_buttons.data());
      }
    } else {
      hr = list->ThumbBarAddButtons(hwnd_, static_cast<UINT>(kMaxThumbnailButtons),
                                    native_buttons.data());
    }
    if (SUCCEEDED(hr)) {
      thumbbar_initialized_ = true;
    }

    std::array<HICON, kMaxThumbnailButtons> old_icons{};
    {
      std::lock_guard<std::mutex> lock(mutex_);
      old_icons = slot_hicons_;
      slot_hicons_ = new_icons;
    }
    for (HICON old_icon : old_icons) {
      if (old_icon) {
        DestroyIcon(old_icon);
      }
    }
    return SUCCEEDED(hr) || !IsWindowVisible(hwnd_);
  }

  void ReplayAllOnWindowThread() {
    if (!IsAlive()) {
      return;
    }
    // Rebind ITaskbarList3 whenever the shell creates or recreates this
    // window's taskbar button (first show, restore after hiding, or Explorer
    // restart), then replay active state.
    if (taskbar_) {
      taskbar_->Release();
      taskbar_ = nullptr;
    }
    thumbbar_initialized_ = false;
    if (!EnsureTaskbarComOnWindowThread()) {
      return;
    }

    TaskbarProgressState progress_state = TaskbarProgressState::None;
    double progress_value = 0.0;
    HICON overlay_icon = nullptr;
    std::wstring overlay_desc;
    bool has_buttons = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      progress_state = progress_state_;
      progress_value = progress_value_;
      overlay_icon = overlay_hicon_;
      overlay_desc = overlay_wdescription_;
      has_buttons = !buttons_.empty();
    }

    if (progress_state != TaskbarProgressState::None) {
      ApplyProgressOnWindowThread(progress_state, progress_value);
    }
    if (overlay_icon) {
      ApplyOverlayIconOnWindowThread(overlay_icon, overlay_desc);
    }
    if (has_buttons) {
      SyncThumbnailToolbarOnWindowThread();
    }
    if (custom_thumbnail_active_ && thumbnail_bitmap_) {
      BOOL enable = TRUE;
      DwmSetWindowAttribute(hwnd_, DWMWA_FORCE_ICONIC_REPRESENTATION, &enable, sizeof(enable));
      DwmSetWindowAttribute(hwnd_, DWMWA_HAS_ICONIC_BITMAP, &enable, sizeof(enable));
      DwmInvalidateIconicBitmaps(hwnd_);
    }
  }

  bool SendIconicThumbnailOnWindowThread(int max_w, int max_h) {
    if (!custom_thumbnail_active_ || !thumbnail_bitmap_) {
      return false;
    }
    if (max_w <= 0) {
      max_w = 200;
    }
    if (max_h <= 0) {
      max_h = 200;
    }
    const float img_w = static_cast<float>(thumbnail_bitmap_->GetWidth());
    const float img_h = static_cast<float>(thumbnail_bitmap_->GetHeight());
    if (img_w <= 0.0f || img_h <= 0.0f) {
      return false;
    }
    const float scale =
        (std::min)(static_cast<float>(max_w) / img_w, static_cast<float>(max_h) / img_h);
    const int target_w = (std::max)(1, static_cast<int>(img_w * scale));
    const int target_h = (std::max)(1, static_cast<int>(img_h * scale));

    HBITMAP hbmp = RenderThumbnailToDib(thumbnail_bitmap_.get(), target_w, target_h);
    if (hbmp) {
      DwmSetIconicThumbnail(hwnd_, hbmp, 0);
      DeleteObject(hbmp);
    }
    return true;
  }

  bool SendIconicLivePreviewOnWindowThread() {
    if (!custom_thumbnail_active_) {
      return false;
    }
    HBITMAP hbmp = nullptr;
    if (!IsIconic(hwnd_) && IsWindowVisible(hwnd_)) {
      hbmp = CaptureWindowToDib(hwnd_);
    }
    if (!hbmp) {
      RECT rc{};
      WINDOWPLACEMENT placement{};
      placement.length = sizeof(WINDOWPLACEMENT);
      if (GetWindowPlacement(hwnd_, &placement)) {
        rc = placement.rcNormalPosition;
      } else if (!GetWindowRect(hwnd_, &rc)) {
        return true;
      }
      hbmp = ComposeCoverPreviewDib(thumbnail_bitmap_.get(), rc.right - rc.left,
                                    rc.bottom - rc.top);
    }
    if (hbmp) {
      DwmSetIconicLivePreviewBitmap(hwnd_, hbmp, nullptr, 0);
      DeleteObject(hbmp);
    }
    return true;
  }

  void HandleButtonClicked(size_t slot) {
    std::shared_ptr<TaskbarThumbnailButton> button;
    std::vector<std::shared_ptr<WindowTaskbar>> live_wrappers;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (slot >= buttons_.size()) {
        return;
      }
      button = buttons_[slot];
      wrappers_.erase(
          std::remove_if(wrappers_.begin(), wrappers_.end(),
                         [&live_wrappers](const std::weak_ptr<WindowTaskbar>& w) {
                           if (auto locked = w.lock()) {
                             live_wrappers.push_back(std::move(locked));
                             return false;
                           }
                           return true;
                         }),
          wrappers_.end());
    }
    if (!button) {
      return;
    }
    const TaskbarThumbnailButtonId button_id = button->GetId();
    if (Hooks().emit_button_clicked) {
      Hooks().emit_button_clicked(button, button_id);
    }
    if (Hooks().emit_taskbar_clicked) {
      for (const auto& wrapper : live_wrappers) {
        Hooks().emit_taskbar_clicked(wrapper, button_id);
      }
    }
  }

  void OnNativeDestroy() {
    std::vector<std::shared_ptr<TaskbarThumbnailButton>> detached;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      alive_ = false;
      detached.swap(buttons_);
      wrappers_.clear();
      overlay_image_.reset();
      thumbnail_image_.reset();
    }
    custom_thumbnail_active_ = false;
    thumbnail_bitmap_.reset();
    for (const auto& button : detached) {
      if (button && Hooks().detach) {
        Hooks().detach(*button, this);
      }
    }
    DestroyOwnedIcons();
    ReleaseComOnCurrentThread();
    subclass_installed_ = false;
    thumbbar_initialized_ = false;

    std::shared_ptr<TaskbarState> keep_alive;
    {
      std::lock_guard<std::mutex> lock(StateRegistryMutex());
      auto& reg = StateRegistry();
      auto it = reg.find(hwnd_);
      if (it != reg.end() && it->second.get() == this) {
        keep_alive = std::move(it->second);
        reg.erase(it);
      }
    }
  }

  static LRESULT CALLBACK SubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                       UINT_PTR subclass_id, DWORD_PTR ref_data) {
    auto* raw_state = reinterpret_cast<TaskbarState*>(ref_data);
    if (msg == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, SubclassProc, subclass_id);
      if (raw_state) {
        raw_state->OnNativeDestroy();
      }
      return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (raw_state) {
      if (msg == GetTaskbarButtonCreatedMessage()) {
        auto keep_alive = raw_state->shared_from_this();
        keep_alive->ReplayAllOnWindowThread();
      } else if (msg == WM_COMMAND && HIWORD(wp) == THBN_CLICKED) {
        const UINT cmd_id = LOWORD(wp);
        if (cmd_id >= kThumbButtonBaseId && cmd_id < kThumbButtonBaseId + kMaxThumbnailButtons) {
          auto keep_alive = raw_state->shared_from_this();
          keep_alive->HandleButtonClicked(static_cast<size_t>(cmd_id - kThumbButtonBaseId));
          return 0;
        }
      } else if (msg == WM_DWMSENDICONICTHUMBNAIL) {
        auto keep_alive = raw_state->shared_from_this();
        if (keep_alive->SendIconicThumbnailOnWindowThread(LOWORD(lp), HIWORD(lp))) {
          return 0;
        }
      } else if (msg == WM_DWMSENDICONICLIVEPREVIEWBITMAP) {
        auto keep_alive = raw_state->shared_from_this();
        if (keep_alive->SendIconicLivePreviewOnWindowThread()) {
          return 0;
        }
      }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
  }

  HWND hwnd_ = nullptr;
  mutable std::mutex mutex_;
  bool alive_ = true;

  // Accessed on the window's owning thread only.
  bool subclass_installed_ = false;
  bool com_initialized_ = false;
  bool thumbbar_initialized_ = false;
  ITaskbarList3* taskbar_ = nullptr;

  TaskbarProgressState progress_state_ = TaskbarProgressState::None;
  double progress_value_ = 0.0;

  std::shared_ptr<Image> overlay_image_;
  std::string overlay_description_;
  std::wstring overlay_wdescription_;
  HICON overlay_hicon_ = nullptr;

  std::shared_ptr<Image> thumbnail_image_;
  std::unique_ptr<Gdiplus::Bitmap> thumbnail_bitmap_;
  bool custom_thumbnail_active_ = false;

  std::vector<std::shared_ptr<TaskbarThumbnailButton>> buttons_;
  std::array<HICON, kMaxThumbnailButtons> slot_hicons_{};
  std::vector<std::weak_ptr<WindowTaskbar>> wrappers_;
};

std::shared_ptr<TaskbarState> GetOrCreateState(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return nullptr;
  }
  std::shared_ptr<TaskbarState> state;
  {
    std::lock_guard<std::mutex> lock(StateRegistryMutex());
    auto& reg = StateRegistry();
    auto it = reg.find(hwnd);
    if (it != reg.end() && it->second && it->second->IsAlive()) {
      return it->second;
    }
    state = std::make_shared<TaskbarState>(hwnd);
    reg[hwnd] = state;
  }
  state->EnsureSubclassInstalled();
  return state;
}

}  // namespace

namespace detail {

bool ApplyApplicationProgressToWindow(HWND hwnd, double progress) {
  auto state = GetOrCreateState(hwnd);
  return state ? state->ApplyFromApplicationProgress(progress) : false;
}

bool ApplyApplicationOverlayIconToWindow(HWND hwnd, HICON owned_icon,
                                         const std::wstring& description) {
  auto state = GetOrCreateState(hwnd);
  if (!state) {
    if (owned_icon) {
      DestroyIcon(owned_icon);
    }
    return false;
  }
  return state->ApplyFromApplicationOverlayIcon(owned_icon, description);
}

}  // namespace detail

// ---------------------------------------------------------------------------
// WindowTaskbar::Impl (Windows)
// ---------------------------------------------------------------------------

struct WindowTaskbar::Impl::Platform {
  std::shared_ptr<TaskbarState> state;

  static void EnsureHooksInstalled() {
    static const bool installed = [] {
      auto& h = Hooks();
      h.snapshot = [](TaskbarThumbnailButton& button) {
        return WindowTaskbar::Impl::GetButtonImpl(button)->Snapshot();
      };
      h.try_attach = [](TaskbarThumbnailButton& button, void* owner, std::function<void()> cb) {
        return WindowTaskbar::Impl::GetButtonImpl(button)->TryAttach(owner, std::move(cb));
      };
      h.detach = [](TaskbarThumbnailButton& button, void* owner) {
        WindowTaskbar::Impl::GetButtonImpl(button)->Detach(owner);
      };
      h.emit_button_clicked = &WindowTaskbar::Impl::EmitButtonClicked;
      h.emit_taskbar_clicked = &WindowTaskbar::Impl::EmitTaskbarClicked;
      return true;
    }();
    (void)installed;
  }
};

WindowTaskbar::Impl::Impl(void* native_window_handle)
    : native_window(native_window_handle), platform(std::make_unique<Platform>()) {
  Platform::EnsureHooksInstalled();
  platform->state = GetOrCreateState(static_cast<HWND>(native_window_handle));
}

WindowTaskbar::Impl::~Impl() = default;

bool WindowTaskbar::Impl::IsPlatformSupported() {
  return FindWindowW(L"Shell_TrayWnd", nullptr) != nullptr;
}

size_t WindowTaskbar::Impl::GetPlatformMaxThumbnailButtonCount() {
  return kMaxThumbnailButtons;
}

bool WindowTaskbar::Impl::IsNativeWindowValid(void* native_window_handle) {
  HWND hwnd = static_cast<HWND>(native_window_handle);
  return hwnd != nullptr && IsWindow(hwnd) != FALSE;
}

void WindowTaskbar::Impl::RegisterWrapper(const std::shared_ptr<WindowTaskbar>& wrapper) {
  if (platform && platform->state) {
    platform->state->RegisterWrapper(wrapper);
  }
}

bool WindowTaskbar::Impl::SetProgressState(TaskbarProgressState state) {
  return platform && platform->state && platform->state->SetProgressState(state);
}

TaskbarProgressState WindowTaskbar::Impl::GetProgressState() const {
  return (platform && platform->state) ? platform->state->GetProgressState()
                                       : TaskbarProgressState::None;
}

bool WindowTaskbar::Impl::SetProgressValue(double progress) {
  return platform && platform->state && platform->state->SetProgressValue(progress);
}

double WindowTaskbar::Impl::GetProgressValue() const {
  return (platform && platform->state) ? platform->state->GetProgressValue() : 0.0;
}

bool WindowTaskbar::Impl::SetOverlayIcon(std::shared_ptr<Image> icon,
                                         const std::string& description) {
  return platform && platform->state &&
         platform->state->SetOverlayIcon(std::move(icon), description);
}

std::shared_ptr<Image> WindowTaskbar::Impl::GetOverlayIcon() const {
  return (platform && platform->state) ? platform->state->GetOverlayIcon() : nullptr;
}

std::string WindowTaskbar::Impl::GetOverlayIconDescription() const {
  return (platform && platform->state) ? platform->state->GetOverlayIconDescription()
                                       : std::string();
}

bool WindowTaskbar::Impl::SetThumbnail(std::shared_ptr<Image> thumbnail) {
  return platform && platform->state && platform->state->SetThumbnail(std::move(thumbnail));
}

std::shared_ptr<Image> WindowTaskbar::Impl::GetThumbnail() const {
  return (platform && platform->state) ? platform->state->GetThumbnail() : nullptr;
}

bool WindowTaskbar::Impl::ResetThumbnail() {
  return platform && platform->state && platform->state->ResetThumbnail();
}

bool WindowTaskbar::Impl::AddThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button) {
  return platform && platform->state &&
         platform->state->InsertThumbnailButton(0, std::move(button), true);
}

bool WindowTaskbar::Impl::InsertThumbnailButton(size_t index,
                                                std::shared_ptr<TaskbarThumbnailButton> button) {
  return platform && platform->state &&
         platform->state->InsertThumbnailButton(index, std::move(button), false);
}

bool WindowTaskbar::Impl::RemoveThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button) {
  return platform && platform->state && platform->state->RemoveThumbnailButton(button);
}

bool WindowTaskbar::Impl::RemoveThumbnailButtonById(TaskbarThumbnailButtonId button_id) {
  return platform && platform->state && platform->state->RemoveThumbnailButtonById(button_id);
}

bool WindowTaskbar::Impl::RemoveThumbnailButtonAt(size_t index) {
  return platform && platform->state && platform->state->RemoveThumbnailButtonAt(index);
}

void WindowTaskbar::Impl::ClearThumbnailButtons() {
  if (platform && platform->state) {
    platform->state->ClearThumbnailButtons();
  }
}

size_t WindowTaskbar::Impl::GetThumbnailButtonCount() const {
  return (platform && platform->state) ? platform->state->GetThumbnailButtonCount() : 0;
}

std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::Impl::GetThumbnailButtonAt(
    size_t index) const {
  return (platform && platform->state) ? platform->state->GetThumbnailButtonAt(index) : nullptr;
}

std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::Impl::GetThumbnailButtonById(
    TaskbarThumbnailButtonId button_id) const {
  return (platform && platform->state) ? platform->state->GetThumbnailButtonById(button_id)
                                       : nullptr;
}

std::vector<std::shared_ptr<TaskbarThumbnailButton>>
WindowTaskbar::Impl::GetAllThumbnailButtons() const {
  return (platform && platform->state)
             ? platform->state->GetAllThumbnailButtons()
             : std::vector<std::shared_ptr<TaskbarThumbnailButton>>{};
}

bool WindowTaskbar::Impl::StartFlashing(const TaskbarFlashOptions& options) {
  return platform && platform->state && platform->state->StartFlashing(options);
}

bool WindowTaskbar::Impl::StopFlashing() {
  return platform && platform->state && platform->state->StopFlashing();
}

}  // namespace nativeapi
