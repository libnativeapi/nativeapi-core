#include "screen_capturer.h"
#include "foundation/log.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_map>
#include "foundation/dispatcher.h"
#include "screen_capture_backend.h"
#include "window_manager.h"

namespace nativeapi {
namespace {
std::atomic<bool> picker_busy{false};
std::atomic<ViewCaptureRequestId> next_view_capture_id{1};

struct ActiveViewCapture {
  ViewCaptureRequestId id = 0;
  std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
  std::atomic<bool> settled{false};
  std::mutex hook_mutex;
  std::function<void()> cancel_hook;
  ViewBackend view_backend = ViewBackend::Native;
  ViewCaptureMethod resolved_method = ViewCaptureMethod::DirectSnapshot;
  std::function<void(const ViewCaptureResult&)> callback;
};

struct ViewCaptureRegistry {
  std::mutex mutex;
  std::unordered_map<ViewCaptureRequestId, std::shared_ptr<ActiveViewCapture>> active;
};

ViewCaptureRegistry& GetViewCaptureRegistry() {
  // Immortal like WindowRegistry / LiveViewRegistry so late settlements during
  // static teardown never touch a destroyed mutex or map.
  static auto* registry = new ViewCaptureRegistry();
  return *registry;
}

template <typename F> void Deliver(F callback) {
  // Dispatcher teardown revokes delivery; never call a UI callback on the worker.
  RunOnMainThread(std::move(callback));
}

void SettleViewCapture(const std::shared_ptr<ActiveViewCapture>& state,
                       ViewCaptureResult result) {
  if (!state || state->settled.exchange(true)) {
    return;
  }
  {
    auto& registry = GetViewCaptureRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.active.erase(state->id);
  }
  {
    std::lock_guard<std::mutex> lock(state->hook_mutex);
    state->cancel_hook = nullptr;
  }
  if (result.status != ViewCaptureStatus::Succeeded) {
    result.image.reset();
    result.pixel_size = {0, 0};
    result.scale_factor = 0.0;
    result.pixel_format = ViewCapturePixelFormat::Unknown;
    result.color_space = ViewCaptureColorSpace::Unknown;
    result.occlusion_behavior = ViewCaptureOcclusionBehavior::Unknown;
    result.preserves_transparency = false;
  }
  Deliver([state, result = std::move(result)]() mutable {
    auto cb = std::move(state->callback);
    if (cb) {
      cb(result);
    }
  });
}

ViewCaptureMethod ResolveRequestedMethod(ViewCaptureMethod method) {
  if (method == ViewCaptureMethod::Auto) {
    return ViewCaptureMethod::DirectSnapshot;
  }
  return method;
}
}  // namespace
bool ScreenCapturer::IsSupported() {
  try { return IsMainThreadDispatchSupported() && detail::CaptureBackendSupported(); }
  catch (...) { return false; }
}
bool ScreenCapturer::IsSourceSelectionSupported() {
  try { return IsSupported() && detail::CapturePickerSupported(); }
  catch (...) { return false; }
}
bool ScreenCapturer::IsDirectCaptureSupported(CaptureSourceType type) {
  if (type != CaptureSourceType::Display && type != CaptureSourceType::Window) {
    return false;
  }
  try { return IsSupported() && detail::CaptureDirectSupported(type); }
  catch (...) { return false; }
}
void ScreenCapturer::SelectSource(const CaptureSourceSelectionOptions& options,
    std::function<void(bool, std::shared_ptr<CaptureSource>)> callback) {
  if (!callback) return;
  if (!IsMainThreadDispatchSupported()) { callback(false, nullptr); return; }
  if (!IsSourceSelectionSupported() || (!options.allow_displays && !options.allow_windows) ||
      picker_busy.exchange(true)) {
    Deliver([callback] { callback(false, nullptr); }); return;
  }
  auto once = std::make_shared<std::atomic<bool>>(false);
  auto picker_guard = std::shared_ptr<void>(nullptr, [](void*) { picker_busy.store(false); });
  auto finish = [callback, once, options, picker_guard](bool ok, std::shared_ptr<detail::CaptureTarget> target) mutable {
    if (once->exchange(true)) return;
    std::shared_ptr<CaptureSource> source;
    try {
      if (target) {
        auto type = target->Type();
        if ((type == CaptureSourceType::Window && options.allow_windows) ||
            (type == CaptureSourceType::Display && options.allow_displays) ||
            (type == CaptureSourceType::Unknown && options.allow_windows && options.allow_displays))
          source = detail::CaptureAccess::Wrap(std::move(target));
        else ok = false;
      }
    } catch (...) { ok = false; }
    Deliver([callback, ok, source, picker_guard = std::move(picker_guard)]() mutable {
      picker_guard.reset();
      callback(ok, ok ? source : nullptr);
    });
  };
  try {
    auto resolved = options;
    if (!resolved.parent_window) resolved.parent_window = WindowManager::GetInstance().GetCurrent();
    detail::SelectCaptureTarget(resolved, finish);
  } catch (...) { finish(false, nullptr); }
}

void ScreenCapturer::Capture(std::shared_ptr<CaptureSource> source,
    const ScreenCaptureOptions& options, std::function<void(bool, std::shared_ptr<Image>)> callback) {
  if (!callback) return;
  if (!IsMainThreadDispatchSupported()) { callback(false, nullptr); return; }
  auto lease = std::make_shared<detail::CaptureLease>(std::move(source));
  if (!lease->target || !IsSupported() || !detail::ValidCaptureOptions(options)) {
    lease.reset();
    Deliver([callback] { callback(false, nullptr); }); return;
  }
  try {
    std::thread([lease, callback, options]() mutable {
      std::shared_ptr<Image> image;
      try {
        std::atomic<bool> cancel{false};
        std::string error;
        auto stream = lease->target->Open(options, 30, cancel, error);
        if (stream) {
          auto deadline = detail::CaptureClock::now() + std::chrono::seconds(15);
          while (detail::CaptureClock::now() < deadline && error.empty()) {
            auto frame = stream->NextFrame(100, error);
            if (!frame) continue;
            detail::CaptureFrame cropped;
            if (detail::CropCaptureFrame(*frame, options, cropped))
              image = detail::CaptureFrameImage(cropped);
            break;
          }
          if (!stream->Stop(error) || !error.empty()) {
            NATIVEAPI_LOG_ERROR("ScreenCapturer",
                                "Capture stream failed: "
                                    << (error.empty() ? "Stop returned false" : error));
            image.reset();
          } else if (!image) {
            NATIVEAPI_LOG_ERROR("ScreenCapturer", "Capture timed out or failed to produce frame");
          }
        } else {
          NATIVEAPI_LOG_ERROR("ScreenCapturer",
                              "Failed to open capture stream: "
                                  << (error.empty() ? "unknown error" : error));
        }
      } catch (...) { image.reset(); }
      Deliver([lease = std::move(lease), callback, image]() mutable {
        lease.reset();
        callback(image != nullptr, image);
      });
    }).detach();
  } catch (...) {
    lease.reset();
    Deliver([callback] { callback(false, nullptr); });
  }
}

bool ScreenCapturer::IsViewCaptureSupported(ViewCaptureMethod method) {
  try {
    return IsViewCaptureSupportedForBackend(View::GetDefaultBackend(), method);
  } catch (...) {
    return false;
  }
}

bool ScreenCapturer::IsViewCaptureSupportedForBackend(ViewBackend backend,
                                                      ViewCaptureMethod method) {
  if (method != ViewCaptureMethod::Auto && method != ViewCaptureMethod::DirectSnapshot &&
      method != ViewCaptureMethod::WindowCrop) {
    return false;
  }
  try {
    if (!IsMainThreadDispatchSupported() || !View::IsSupported() ||
        !View::IsBackendSupported(backend)) {
      return false;
    }
    return detail::CaptureViewBackendSupported(backend, ResolveRequestedMethod(method));
  } catch (...) {
    return false;
  }
}

ViewCaptureRequestId ScreenCapturer::CaptureView(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    std::function<void(const ViewCaptureResult&)> callback) {
  if (!callback) {
    return 0;
  }
  const ViewBackend view_backend = view ? view->GetBackend() : View::GetDefaultBackend();
  const ViewCaptureMethod resolved_method = ResolveRequestedMethod(options.method);
  if (!IsMainThreadDispatchSupported()) {
    ViewCaptureResult result;
    result.status =
        View::IsSupported() ? ViewCaptureStatus::Failed : ViewCaptureStatus::Unsupported;
    result.method = resolved_method;
    result.view_backend = view_backend;
    result.error_message = View::IsSupported() ? "Main thread dispatcher is unavailable"
                                               : "Views are unsupported on this platform";
    callback(result);
    return 0;
  }

  auto state = std::make_shared<ActiveViewCapture>();
  ViewCaptureRequestId request_id = next_view_capture_id.fetch_add(1, std::memory_order_relaxed);
  if (request_id == 0) {
    request_id = next_view_capture_id.fetch_add(1, std::memory_order_relaxed);
  }
  state->id = request_id;
  state->view_backend = view_backend;
  state->resolved_method = resolved_method;
  state->callback = std::move(callback);

  bool was_mounted = false;
  try {
    was_mounted = view ? detail::IsViewMountedNow(view) : false;
  } catch (...) {
    was_mounted = false;
  }

  {
    auto& registry = GetViewCaptureRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.active.emplace(request_id, state);
  }

  const bool posted = RunOnMainThread(
      [state, view = std::move(view), options, resolved_method, was_mounted]() mutable {
        if (state->cancel->load() || state->settled.load()) {
          return;
        }
        auto fail = [&](ViewCaptureStatus status, const std::string& message) {
          ViewCaptureResult result;
          result.status = status;
          result.method = resolved_method;
          result.view_backend = state->view_backend;
          result.error_message = message;
          SettleViewCapture(state, std::move(result));
        };

        std::string error;
        const ViewCaptureStatus opt_status =
            detail::ValidateViewCaptureOptions(options, resolved_method, error);
        if (opt_status != ViewCaptureStatus::Succeeded) {
          fail(opt_status, error);
          return;
        }
        if (!View::IsSupported() || !View::IsBackendSupported(state->view_backend) ||
            !detail::CaptureViewBackendSupported(state->view_backend, resolved_method)) {
          fail(ViewCaptureStatus::Unsupported,
               "View capture method is unsupported for this platform or view backend");
          return;
        }
        if (!view) {
          fail(ViewCaptureStatus::NotMounted, "Target view is null");
          return;
        }

        auto set_cancel_hook = [state](std::function<void()> hook) {
          bool run_now = false;
          {
            std::lock_guard<std::mutex> lock(state->hook_mutex);
            if (state->cancel->load() || state->settled.load()) {
              run_now = true;
            } else {
              state->cancel_hook = std::move(hook);
            }
          }
          if (run_now && hook) {
            try {
              hook();
            } catch (...) {
            }
          }
        };

        auto finish = [state](ViewCaptureResult result) {
          if (result.status == ViewCaptureStatus::Succeeded) {
            result.view_backend = state->view_backend;
            if (result.method == ViewCaptureMethod::Auto) {
              result.method = state->resolved_method;
            }
          } else {
            if (result.view_backend == ViewBackend::Native &&
                state->view_backend != ViewBackend::Native) {
              result.view_backend = state->view_backend;
            }
            if (result.method == ViewCaptureMethod::Auto) {
              result.method = state->resolved_method;
            }
          }
          SettleViewCapture(state, std::move(result));
        };

        try {
          detail::StartPlatformViewCapture(std::move(view), options, resolved_method, was_mounted,
                                           state->cancel, std::move(set_cancel_hook),
                                           std::move(finish));
        } catch (const std::exception& e) {
          fail(ViewCaptureStatus::Failed, e.what());
        } catch (...) {
          fail(ViewCaptureStatus::Failed, "Unexpected view capture failure");
        }
      });

  if (!posted) {
    {
      auto& registry = GetViewCaptureRegistry();
      std::lock_guard<std::mutex> lock(registry.mutex);
      registry.active.erase(request_id);
    }
    state->settled.store(true);
    return 0;
  }

  return request_id;
}

bool ScreenCapturer::CancelViewCapture(ViewCaptureRequestId request_id) {
  if (request_id == 0) {
    return false;
  }
  std::shared_ptr<ActiveViewCapture> state;
  {
    auto& registry = GetViewCaptureRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    auto it = registry.active.find(request_id);
    if (it == registry.active.end()) {
      return false;
    }
    state = it->second;
  }
  state->cancel->store(true);
  std::function<void()> hook;
  {
    std::lock_guard<std::mutex> lock(state->hook_mutex);
    hook = std::move(state->cancel_hook);
  }
  if (hook) {
    try {
      hook();
    } catch (...) {
    }
  }
  if (state->settled.exchange(true)) {
    return false;
  }
  {
    auto& registry = GetViewCaptureRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.active.erase(request_id);
  }
  ViewCaptureResult cancelled;
  cancelled.status = ViewCaptureStatus::Cancelled;
  cancelled.method = state->resolved_method;
  cancelled.view_backend = state->view_backend;
  cancelled.error_message = "View capture was cancelled";
  Deliver([state, result = std::move(cancelled)]() mutable {
    auto cb = std::move(state->callback);
    if (cb) {
      cb(result);
    }
  });
  return true;
}

bool ScreenCapturer::IsViewCapturePending(ViewCaptureRequestId request_id) {
  if (request_id == 0) {
    return false;
  }
  auto& registry = GetViewCaptureRegistry();
  std::lock_guard<std::mutex> lock(registry.mutex);
  auto it = registry.active.find(request_id);
  return it != registry.active.end() && !it->second->settled.load();
}
}  // namespace nativeapi
