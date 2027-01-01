#include "system_colors.h"
#include "system_colors_impl.h"

#include <atomic>
#include <utility>
#include <vector>

namespace nativeapi {

namespace {

std::atomic<SystemColorsInternal::Impl*> g_system_colors_impl{nullptr};

bool ColorEqual(const Color& a, const Color& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool EntryEqual(const SystemColorEntry& a, const SystemColorEntry& b) {
  return a.available == b.available && a.source == b.source && ColorEqual(a.color, b.color);
}

bool SnapshotEqual(const SystemColorsSnapshot& a, const SystemColorsSnapshot& b) {
  return a.valid == b.valid && a.window_id == b.window_id && a.backend == b.backend &&
         a.color_space == b.color_space && a.effective_brightness == b.effective_brightness &&
         a.high_contrast == b.high_contrast && a.window_active == b.window_active &&
         a.per_window_appearance_supported == b.per_window_appearance_supported &&
         EntryEqual(a.primary_text, b.primary_text) &&
         EntryEqual(a.secondary_text, b.secondary_text) &&
         EntryEqual(a.disabled_text, b.disabled_text) &&
         EntryEqual(a.window_background, b.window_background) &&
         EntryEqual(a.control_background, b.control_background) &&
         EntryEqual(a.separator, b.separator) && EntryEqual(a.accent, b.accent) &&
         EntryEqual(a.selected_background, b.selected_background) &&
         EntryEqual(a.selected_text, b.selected_text) &&
         EntryEqual(a.unfocused_selected_background, b.unfocused_selected_background) &&
         EntryEqual(a.unfocused_selected_text, b.unfocused_selected_text) &&
         EntryEqual(a.focus_ring, b.focus_ring);
}

}  // namespace

namespace detail {

void NotifySystemColorsWindowAppearanceChanged(WindowId window_id) {
  if (window_id == IdAllocator::kInvalidId) {
    return;
  }
  if (auto* impl = g_system_colors_impl.load(std::memory_order_acquire)) {
    impl->NotifyPlatformWindowChanged(window_id, SystemColorChangeReason::WindowAppearance);
  }
}

void NotifySystemColorsApplicationAppearanceChanged() {
  if (auto* impl = g_system_colors_impl.load(std::memory_order_acquire)) {
    impl->NotifyPlatformSystemChanged(SystemColorChangeReason::Theme);
  }
}

}  // namespace detail

SystemColorEntry SystemColorsSnapshot::GetColor(SystemColorRole role) const {
  switch (role) {
    case SystemColorRole::PrimaryText:
      return primary_text;
    case SystemColorRole::SecondaryText:
      return secondary_text;
    case SystemColorRole::DisabledText:
      return disabled_text;
    case SystemColorRole::WindowBackground:
      return window_background;
    case SystemColorRole::ControlBackground:
      return control_background;
    case SystemColorRole::Separator:
      return separator;
    case SystemColorRole::Accent:
      return accent;
    case SystemColorRole::SelectedBackground:
      return selected_background;
    case SystemColorRole::SelectedText:
      return selected_text;
    case SystemColorRole::UnfocusedSelectedBackground:
      return unfocused_selected_background;
    case SystemColorRole::UnfocusedSelectedText:
      return unfocused_selected_text;
    case SystemColorRole::FocusRing:
      return focus_ring;
  }
  return SystemColorEntry{};
}

SystemColorsSnapshot SystemColors::Impl::GetSystemSnapshot(SystemColorBackend backend) {
  SystemColorsSnapshot snapshot{};
  if (!IsNativeBackendSupported(backend)) {
    snapshot.backend = backend;
    return snapshot;
  }
  if (!QueryNativeSystemSnapshot(backend, snapshot)) {
    SystemColorsSnapshot invalid{};
    invalid.backend = backend;
    return invalid;
  }
  return snapshot;
}

SystemColorsSnapshot SystemColors::Impl::GetWindowSnapshot(const std::shared_ptr<Window>& window,
                                                           SystemColorBackend backend) {
  SystemColorsSnapshot snapshot{};
  if (!window || !IsNativeBackendSupported(backend)) {
    snapshot.backend = backend;
    return snapshot;
  }
  if (!QueryNativeWindowSnapshot(window, backend, snapshot)) {
    SystemColorsSnapshot invalid{};
    invalid.backend = backend;
    return invalid;
  }
  return snapshot;
}

bool SystemColors::Impl::ObserveWindow(const std::shared_ptr<Window>& window,
                                       SystemColorBackend backend) {
  if (!window || !IsNativeBackendSupported(backend)) {
    return false;
  }
  const WindowId window_id = window->GetId();
  if (window_id == IdAllocator::kInvalidId) {
    return false;
  }

  SystemColorsSnapshot initial{};
  if (!QueryNativeWindowSnapshot(window, backend, initial) || !initial.valid) {
    return false;
  }

  bool already_observing = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = observed_windows.find(window_id);
    if (it != observed_windows.end()) {
      already_observing = true;
      it->second.window = window;
      it->second.backend = backend;
      it->second.last_snapshot = std::move(initial);
      it->second.has_snapshot = true;
    } else {
      ObservedWindow entry{};
      entry.id = window_id;
      entry.window = window;
      entry.backend = backend;
      entry.last_snapshot = std::move(initial);
      entry.has_snapshot = true;
      observed_windows.emplace(window_id, std::move(entry));
    }
  }

  if (!already_observing) {
    StartNativeWindowListening(window_id, window);
  }
  return true;
}

bool SystemColors::Impl::UnobserveWindow(WindowId window_id) {
  if (window_id == IdAllocator::kInvalidId) {
    return false;
  }
  bool removed = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    removed = observed_windows.erase(window_id) > 0;
  }
  if (removed) {
    StopNativeWindowListening(window_id);
  }
  return removed;
}

bool SystemColors::Impl::IsObservingWindow(WindowId window_id) const {
  if (window_id == IdAllocator::kInvalidId) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  auto it = observed_windows.find(window_id);
  if (it == observed_windows.end()) {
    return false;
  }
  return !it->second.window.expired();
}

bool SystemColors::Impl::Refresh(SystemColorChangeReason reason, bool emit_if_changed) {
  if (!IsNativeSupported()) {
    return false;
  }

  SystemColorsSnapshot next_system{};
  const bool system_ok = QueryNativeSystemSnapshot(SystemColorBackend::Auto, next_system);

  struct PendingEvent {
    WindowId window_id;
    SystemColorsSnapshot snapshot;
  };
  std::vector<PendingEvent> pending_events;

  if (system_ok) {
    bool system_changed = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      system_changed = has_system_snapshot && !SnapshotEqual(last_system_snapshot, next_system);
      last_system_snapshot = next_system;
      has_system_snapshot = true;
    }
    if (emit_if_changed && system_changed) {
      pending_events.push_back({IdAllocator::kInvalidId, std::move(next_system)});
    }
  }

  struct Target {
    WindowId id;
    std::shared_ptr<Window> window;
    SystemColorBackend backend;
  };
  std::vector<Target> targets;
  std::vector<WindowId> expired_ids;
  {
    std::lock_guard<std::mutex> lock(mutex);
    targets.reserve(observed_windows.size());
    for (auto it = observed_windows.begin(); it != observed_windows.end();) {
      if (auto win = it->second.window.lock()) {
        targets.push_back({it->first, std::move(win), it->second.backend});
        ++it;
      } else {
        expired_ids.push_back(it->first);
        it = observed_windows.erase(it);
      }
    }
  }

  for (WindowId expired_id : expired_ids) {
    StopNativeWindowListening(expired_id);
  }

  for (const auto& target : targets) {
    SystemColorsSnapshot next_win{};
    if (!QueryNativeWindowSnapshot(target.window, target.backend, next_win) || !next_win.valid) {
      // Window native handle is no longer valid; prune observation.
      bool erased = false;
      {
        std::lock_guard<std::mutex> lock(mutex);
        erased = observed_windows.erase(target.id) > 0;
      }
      if (erased) {
        StopNativeWindowListening(target.id);
      }
      continue;
    }

    bool win_changed = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      auto it = observed_windows.find(target.id);
      if (it == observed_windows.end()) {
        continue;
      }
      win_changed = it->second.has_snapshot && !SnapshotEqual(it->second.last_snapshot, next_win);
      it->second.last_snapshot = next_win;
      it->second.has_snapshot = true;
    }
    if (emit_if_changed && win_changed) {
      pending_events.push_back({target.id, std::move(next_win)});
    }
  }

  if (owner) {
    for (auto& ev : pending_events) {
      owner->EmitAsync(
          std::make_unique<SystemColorsChangedEvent>(ev.window_id, reason, std::move(ev.snapshot)));
    }
  }

  return system_ok;
}

bool SystemColors::Impl::RefreshWindow(const std::shared_ptr<Window>& window,
                                       SystemColorBackend backend,
                                       SystemColorChangeReason reason,
                                       bool emit_if_changed) {
  if (!window || !IsNativeBackendSupported(backend)) {
    return false;
  }
  const WindowId window_id = window->GetId();
  if (window_id == IdAllocator::kInvalidId) {
    return false;
  }

  SystemColorsSnapshot next{};
  if (!QueryNativeWindowSnapshot(window, backend, next) || !next.valid) {
    bool erased = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      erased = observed_windows.erase(window_id) > 0;
    }
    if (erased) {
      StopNativeWindowListening(window_id);
    }
    return false;
  }

  bool changed = false;
  bool is_observed = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = observed_windows.find(window_id);
    if (it != observed_windows.end()) {
      is_observed = true;
      changed = it->second.has_snapshot && !SnapshotEqual(it->second.last_snapshot, next);
      it->second.last_snapshot = next;
      it->second.has_snapshot = true;
    }
  }

  if (emit_if_changed && is_observed && changed && owner) {
    owner->EmitAsync(
        std::make_unique<SystemColorsChangedEvent>(window_id, reason, std::move(next)));
  }
  return true;
}

void SystemColors::Impl::NotifyPlatformSystemChanged(SystemColorChangeReason reason) {
  Refresh(reason, true);
}

void SystemColors::Impl::NotifyPlatformWindowChanged(WindowId window_id,
                                                     SystemColorChangeReason reason) {
  std::shared_ptr<Window> window;
  SystemColorBackend backend = SystemColorBackend::Auto;
  bool found = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = observed_windows.find(window_id);
    if (it != observed_windows.end()) {
      found = true;
      window = it->second.window.lock();
      backend = it->second.backend;
      if (!window) {
        observed_windows.erase(it);
      }
    }
  }
  if (!found) {
    return;
  }
  if (!window) {
    StopNativeWindowListening(window_id);
    return;
  }
  RefreshWindow(window, backend, reason, true);
}

void SystemColors::Impl::NotifyPlatformWindowDestroyed(WindowId window_id) {
  bool erased = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    erased = observed_windows.erase(window_id) > 0;
  }
  if (erased) {
    StopNativeWindowListening(window_id);
  }
}

void SystemColors::Impl::StartListening() {
  bool should_start = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!listening) {
      listening = true;
      should_start = true;
    }
  }
  if (should_start) {
    if (IsNativeSupported()) {
      SystemColorsSnapshot initial{};
      if (QueryNativeSystemSnapshot(SystemColorBackend::Auto, initial) && initial.valid) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!has_system_snapshot) {
          last_system_snapshot = std::move(initial);
          has_system_snapshot = true;
        }
      }
    }
    StartNativeSystemListening();
  }
}

void SystemColors::Impl::StopListening() {
  bool should_stop = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (listening) {
      listening = false;
      should_stop = true;
    }
  }
  if (should_stop) {
    StopNativeSystemListening();
  }
}

void SystemColors::Impl::ShutdownAll() {
  g_system_colors_impl.store(nullptr, std::memory_order_release);
  StopListening();
  {
    std::lock_guard<std::mutex> lock(mutex);
    observed_windows.clear();
  }
  StopAllNativeWindowListening();
}

bool SystemColors::IsSupported() {
  return Impl::IsNativeSupported();
}

bool SystemColors::IsBackendSupported(SystemColorBackend backend) {
  return Impl::IsNativeBackendSupported(backend);
}

bool SystemColors::IsPerWindowAppearanceSupported(SystemColorBackend backend) {
  return Impl::IsNativePerWindowAppearanceSupported(backend);
}

SystemColors& SystemColors::GetInstance() {
  static SystemColors instance;
  return instance;
}

SystemColors::SystemColors() : pimpl_(std::make_unique<Impl>(this)) {
  g_system_colors_impl.store(pimpl_.get(), std::memory_order_release);
}

SystemColors::~SystemColors() {
  ShutdownEmitter();
  if (pimpl_) {
    pimpl_->ShutdownAll();
  }
}

SystemColorsSnapshot SystemColors::GetSystemSnapshot(SystemColorBackend backend) const {
  return pimpl_->GetSystemSnapshot(backend);
}

SystemColorsSnapshot SystemColors::GetWindowSnapshot(std::shared_ptr<Window> window,
                                                     SystemColorBackend backend) const {
  return pimpl_->GetWindowSnapshot(window, backend);
}

SystemColorEntry SystemColors::GetSystemColor(SystemColorRole role,
                                              SystemColorBackend backend) const {
  return pimpl_->GetSystemSnapshot(backend).GetColor(role);
}

SystemColorEntry SystemColors::GetWindowColor(std::shared_ptr<Window> window,
                                              SystemColorRole role,
                                              SystemColorBackend backend) const {
  return pimpl_->GetWindowSnapshot(window, backend).GetColor(role);
}

bool SystemColors::ObserveWindow(std::shared_ptr<Window> window, SystemColorBackend backend) {
  return pimpl_->ObserveWindow(window, backend);
}

bool SystemColors::UnobserveWindow(WindowId window_id) {
  return pimpl_->UnobserveWindow(window_id);
}

bool SystemColors::IsObservingWindow(WindowId window_id) const {
  return pimpl_->IsObservingWindow(window_id);
}

bool SystemColors::Refresh() {
  return pimpl_->Refresh(SystemColorChangeReason::Unknown, true);
}

bool SystemColors::RefreshWindow(std::shared_ptr<Window> window, SystemColorBackend backend) {
  return pimpl_->RefreshWindow(window, backend, SystemColorChangeReason::Unknown, true);
}

void SystemColors::StartEventListening() {
  pimpl_->StartListening();
}

void SystemColors::StopEventListening() {
  pimpl_->StopListening();
}

}  // namespace nativeapi
