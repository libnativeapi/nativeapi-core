// VirtualList on Windows: Win32 scrollable viewport with O(viewport) slot recycling,
// and WinUI 3 ItemsRepeater + ScrollViewer when NATIVEAPI_ENABLE_WINUI3 is enabled.

#include "../../virtual_list.h"

// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// clang-format on
#undef GetCurrentTime

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

#ifdef NATIVEAPI_ENABLE_WINUI3
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#endif

namespace nativeapi {

namespace {

const wchar_t* const kVirtualListWindowClass = L"NativeApiVirtualList";

#ifdef NATIVEAPI_ENABLE_WINUI3
// O(1)-memory IVectorView<IInspectable> exposing `count` boxed row indices to
// WinUI 3 ItemsRepeater without allocating an N-element backing array.
struct VirtualIndexVector
    : winrt::implements<
          VirtualIndexVector,
          winrt::Windows::Foundation::Collections::IVectorView<
              winrt::Windows::Foundation::IInspectable>,
          winrt::Windows::Foundation::Collections::IIterable<
              winrt::Windows::Foundation::IInspectable>> {
  uint32_t count = 0;

  explicit VirtualIndexVector(uint32_t n) : count(n) {}

  winrt::Windows::Foundation::IInspectable GetAt(uint32_t index) const {
    return winrt::box_value(static_cast<int32_t>(index));
  }
  uint32_t Size() const { return count; }
  bool IndexOf(winrt::Windows::Foundation::IInspectable const& value, uint32_t& index) const {
    if (auto boxed = value.try_as<winrt::Windows::Foundation::IPropertyValue>()) {
      const int32_t v = boxed.GetInt32();
      if (v >= 0 && static_cast<uint32_t>(v) < count) {
        index = static_cast<uint32_t>(v);
        return true;
      }
    }
    return false;
  }
  uint32_t GetMany(uint32_t startIndex,
                   winrt::array_view<winrt::Windows::Foundation::IInspectable> items) const {
    uint32_t written = 0;
    for (uint32_t i = 0; i < items.size() && startIndex + i < count; ++i) {
      items[i] = winrt::box_value(static_cast<int32_t>(startIndex + i));
      ++written;
    }
    return written;
  }

  struct Iterator
      : winrt::implements<Iterator,
                          winrt::Windows::Foundation::Collections::IIterator<
                              winrt::Windows::Foundation::IInspectable>> {
    uint32_t index = 0;
    uint32_t total = 0;
    Iterator(uint32_t n) : total(n) {}
    winrt::Windows::Foundation::IInspectable Current() const {
      return winrt::box_value(static_cast<int32_t>(index));
    }
    bool HasCurrent() const { return index < total; }
    bool MoveNext() {
      if (index < total) {
        ++index;
      }
      return index < total;
    }
    uint32_t GetMany(winrt::array_view<winrt::Windows::Foundation::IInspectable> items) {
      uint32_t written = 0;
      while (written < items.size() && index < total) {
        items[written++] = winrt::box_value(static_cast<int32_t>(index++));
      }
      return written;
    }
  };

  winrt::Windows::Foundation::Collections::IIterator<winrt::Windows::Foundation::IInspectable>
  First() const {
    return winrt::make<Iterator>(count);
  }
};

struct VirtualListElementFactory
    : winrt::implements<VirtualListElementFactory, winrt::Microsoft::UI::Xaml::IElementFactory> {
  std::function<int64_t()> alloc_slot;
  std::function<void(int64_t)> on_teardown;
  std::unordered_map<int64_t, winrt::Microsoft::UI::Xaml::Controls::Border>* slot_hosts = nullptr;
  std::vector<winrt::Microsoft::UI::Xaml::Controls::Border> pool;

  winrt::Microsoft::UI::Xaml::UIElement GetElement(
      winrt::Microsoft::UI::Xaml::ElementFactoryGetArgs const&) {
    if (!pool.empty()) {
      auto host = pool.back();
      pool.pop_back();
      return host;
    }
    winrt::Microsoft::UI::Xaml::Controls::Border host;
    host.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
    host.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Stretch);
    const int64_t slot_id = alloc_slot ? alloc_slot() : 0;
    host.Tag(winrt::box_value(slot_id));
    if (slot_hosts) {
      (*slot_hosts)[slot_id] = host;
    }
    return host;
  }

  void RecycleElement(winrt::Microsoft::UI::Xaml::ElementFactoryRecycleArgs const& args) {
    if (auto host = args.Element().try_as<winrt::Microsoft::UI::Xaml::Controls::Border>()) {
      host.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::HeightProperty());
      host.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::WidthProperty());
      if (pool.size() < 32) {
        pool.push_back(host);
      } else {
        int64_t slot_id = 0;
        if (auto tag = host.Tag().try_as<winrt::Windows::Foundation::IPropertyValue>()) {
          slot_id = tag.GetInt64();
        }
        host.Child(nullptr);
        if (slot_hosts) {
          slot_hosts->erase(slot_id);
        }
        if (on_teardown && slot_id > 0) {
          on_teardown(slot_id);
        }
      }
    }
  }
};
#endif

struct VirtualListWinHost {
  VirtualList* owner = nullptr;
  ViewInternal::Impl* impl = nullptr;
  HWND hwnd = nullptr;
  double scroll_px = 0.0;
  void (*viewport_fn)(VirtualList*) = nullptr;
  void (*scroll_delta_fn)(VirtualList*, double) = nullptr;
#ifdef NATIVEAPI_ENABLE_WINUI3
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer xaml_scroll{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ItemsRepeater xaml_repeater{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackLayout xaml_layout{nullptr};
  winrt::com_ptr<VirtualListElementFactory> xaml_factory;
  std::unordered_map<int64_t, winrt::Microsoft::UI::Xaml::Controls::Border> xaml_slot_hosts;
  std::unordered_map<int64_t, double> xaml_slot_extents;
  int xaml_item_count = -1;
  bool xaml_vertical = true;
  bool xaml_layout_initialized = false;
  bool xaml_applied_vertical = true;
  double xaml_applied_spacing = -1.0;
  bool xaml_preparing_slot = false;
  winrt::event_token prepared_token{};
  winrt::event_token clearing_token{};
  winrt::event_token view_changed_token{};
#endif
};

LRESULT CALLBACK VirtualListWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  auto* host = reinterpret_cast<VirtualListWinHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_ERASEBKGND: {
      RECT client{};
      GetClientRect(hwnd, &client);
      HBRUSH brush = CreateSolidBrush(EffectiveBackgroundBehind(hwnd));
      if (brush) {
        FillRect(reinterpret_cast<HDC>(wparam), &client, brush);
        DeleteObject(brush);
      }
      return 1;
    }
    case WM_NCHITTEST:
      if (host && host->impl && !host->impl->hit_test_visible) {
        return HTTRANSPARENT;
      }
      return HTCLIENT;
    case WM_SIZE:
      if (host && host->owner && host->viewport_fn) {
        host->viewport_fn(host->owner);
      }
      return 0;
    case WM_VSCROLL:
    case WM_HSCROLL: {
      if (!host || !host->owner) {
        return 0;
      }
      const int bar = (msg == WM_VSCROLL) ? SB_VERT : SB_HORZ;
      SCROLLINFO si{};
      si.cbSize = sizeof(si);
      si.fMask = SIF_ALL;
      if (!GetScrollInfo(hwnd, bar, &si)) {
        return 0;
      }
      int pos = si.nPos;
      switch (LOWORD(wparam)) {
        case SB_LINEUP:
          pos -= 24;
          break;
        case SB_LINEDOWN:
          pos += 24;
          break;
        case SB_PAGEUP:
          pos -= static_cast<int>(si.nPage);
          break;
        case SB_PAGEDOWN:
          pos += static_cast<int>(si.nPage);
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          pos = si.nTrackPos;
          break;
        default:
          break;
      }
      const int max_pos = std::max(0, si.nMax - static_cast<int>(si.nPage) + 1);
      pos = std::clamp(pos, 0, max_pos);
      host->scroll_px = static_cast<double>(pos);
      si.fMask = SIF_POS;
      si.nPos = pos;
      SetScrollInfo(hwnd, bar, &si, TRUE);
      if (host->viewport_fn) {
        host->viewport_fn(host->owner);
      }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      if (host && host->owner && host->scroll_delta_fn) {
        const short delta = GET_WHEEL_DELTA_WPARAM(wparam);
        host->scroll_delta_fn(host->owner, -static_cast<double>(delta) * 0.5);
      }
      return 0;
    }
    case WM_MOUSEHWHEEL: {
      if (host && host->owner && host->scroll_delta_fn) {
        const short delta = GET_WHEEL_DELTA_WPARAM(wparam);
        host->scroll_delta_fn(host->owner, static_cast<double>(delta) * 0.5);
      }
      return 0;
    }
    case WM_NCDESTROY:
      RemovePropW(hwnd, kViewWheelScrollableProperty);
      break;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void EnsureVirtualListClass() {
  static bool registered = false;
  if (registered) {
    return;
  }
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = VirtualListWndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW, whatever UNICODE says
  wc.lpszClassName = kVirtualListWindowClass;
  RegisterClassExW(&wc);
  registered = true;
}

}  // namespace

View::NativeControl VirtualList::CreateNativeList() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroll;
      winrt::Windows::Foundation::IInspectable boxed = scroll;
      void* raw = winrt::detach_abi(boxed);
      return ViewInternal::NativeControl{raw};
    } catch (...) {
    }
  }
#endif
  EnsureVirtualListClass();
  HWND parent = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!parent) {
    return ViewInternal::NativeControl{nullptr};
  }
  // Omit WS_VSCROLL/WS_HSCROLL so classic 17pt Win32 non-client scrollbars
  // never shrink the client rect or clip right-aligned row badges / card strips.
  HWND hwnd = CreateWindowExW(
      0, kVirtualListWindowClass, L"",
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0,
      parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (hwnd) {
    SetPropW(hwnd, kViewWheelScrollableProperty, reinterpret_cast<HANDLE>(1));
  }
  return ViewInternal::NativeControl{hwnd};
}

void VirtualList::AttachNativeList() {
  auto& impl = ViewInternal::Of(*this);
  auto* host = new VirtualListWinHost();
  host->owner = this;
  host->impl = &impl;
  state_->platform_data = host;

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (impl.platform && impl.platform->xaml && impl.native) {
    try {
      namespace C = winrt::Microsoft::UI::Xaml::Controls;
      winrt::Windows::Foundation::IInspectable unk;
      winrt::copy_from_abi(unk, impl.native);
      if (auto scroll = unk.try_as<C::ScrollViewer>()) {
        host->xaml_scroll = scroll;
        scroll.Background(
            winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
        host->xaml_layout = C::StackLayout{};
        host->xaml_layout.Orientation(C::Orientation::Vertical);
        host->xaml_repeater = C::ItemsRepeater{};
        host->xaml_repeater.HorizontalAlignment(
            winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
        host->xaml_repeater.VerticalAlignment(
            winrt::Microsoft::UI::Xaml::VerticalAlignment::Stretch);
        host->xaml_repeater.Layout(host->xaml_layout);
        host->xaml_factory = winrt::make_self<VirtualListElementFactory>();
        host->xaml_factory->slot_hosts = &host->xaml_slot_hosts;
        host->xaml_factory->alloc_slot = [this]() -> int64_t {
          const int64_t id = AllocateSlotId();
          SlotRecord rec;
          rec.slot_id = id;
          rec.extent = state_->estimated_extent;
          state_->slots.emplace(id, std::move(rec));
          return id;
        };
        host->xaml_factory->on_teardown = [this](int64_t slot_id) {
          state_->slots.erase(slot_id);
          NotifyTeardownSlot(slot_id);
        };
        host->xaml_repeater.ItemTemplate(
            host->xaml_factory.as<winrt::Microsoft::UI::Xaml::IElementFactory>());
        host->prepared_token = host->xaml_repeater.ElementPrepared(
            [this](auto const&, C::ItemsRepeaterElementPreparedEventArgs const& args) {
              if (auto border = args.Element().try_as<C::Border>()) {
                if (auto tag = border.Tag().try_as<winrt::Windows::Foundation::IPropertyValue>()) {
                  auto* h = static_cast<VirtualListWinHost*>(state_->platform_data);
                  const int64_t slot_id = tag.GetInt64();
                  const int row = args.Index();
                  auto it = state_->slots.find(slot_id);
                  if (it != state_->slots.end()) {
                    it->second.active = true;
                    it->second.row_index = row;
                  }
                  const double initial_extent = ExtentForRow(row);
                  auto apply_border_extent = [&](double extent) {
                    auto ext_it = h ? h->xaml_slot_extents.find(slot_id) : std::unordered_map<int64_t, double>::iterator{};
                    const bool same = h && ext_it != h->xaml_slot_extents.end() &&
                                      std::fabs(ext_it->second - extent) <= 1e-4;
                    if (!same) {
                      if (state_->vertical) {
                        border.Height(extent);
                        border.ClearValue(
                            winrt::Microsoft::UI::Xaml::FrameworkElement::WidthProperty());
                      } else {
                        border.Width(extent);
                        border.ClearValue(
                            winrt::Microsoft::UI::Xaml::FrameworkElement::HeightProperty());
                      }
                      if (h) {
                        h->xaml_slot_extents[slot_id] = extent;
                      }
                    }
                  };
                  apply_border_extent(initial_extent);
                  const bool prev_preparing = h ? h->xaml_preparing_slot : false;
                  if (h) {
                    h->xaml_preparing_slot = true;
                  }
                  struct PreparingGuard {
                    VirtualListWinHost* host_ptr;
                    bool prev;
                    ~PreparingGuard() {
                      if (host_ptr) {
                        host_ptr->xaml_preparing_slot = prev;
                      }
                    }
                  } guard{h, prev_preparing};
                  NotifyBindSlot(slot_id, row);
                  // Apply any extent updated during NotifyBindSlot directly to this slot
                  // without triggering an O(K) RefreshNativeList pass over all active slots.
                  apply_border_extent(ExtentForRow(row));
                }
              }
            });
        host->clearing_token = host->xaml_repeater.ElementClearing(
            [this](auto const&, C::ItemsRepeaterElementClearingEventArgs const& args) {
              if (auto border = args.Element().try_as<C::Border>()) {
                if (auto tag = border.Tag().try_as<winrt::Windows::Foundation::IPropertyValue>()) {
                  auto* h = static_cast<VirtualListWinHost*>(state_->platform_data);
                  const int64_t slot_id = tag.GetInt64();
                  if (h) {
                    h->xaml_slot_extents.erase(slot_id);
                  }
                  auto it = state_->slots.find(slot_id);
                  if (it != state_->slots.end()) {
                    it->second.active = false;
                    it->second.row_index = -1;
                  }
                  NotifyRecycleSlot(slot_id);
                }
              }
            });
        host->view_changed_token = scroll.ViewChanged(
            [this](auto const& sender, auto const&) {
              if (auto sv = sender.template try_as<C::ScrollViewer>()) {
                NotifyScrolled((std::max)(0.0, sv.HorizontalOffset()),
                               (std::max)(0.0, sv.VerticalOffset()));
              }
            });
        scroll.Content(host->xaml_repeater);
      }
    } catch (...) {
    }
    return;
  }
#endif

  host->viewport_fn = [](VirtualList* self) {
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<VirtualListWinHost*>(self->state_->platform_data);
    if (!h || !h->hwnd) {
      return;
    }
    RECT rc{};
    GetClientRect(h->hwnd, &rc);
    const double scale = ScaleFor(h->hwnd);
    const double w = static_cast<double>(rc.right - rc.left) / scale;
    const double hh = static_cast<double>(rc.bottom - rc.top) / scale;
    const double vp_main = self->state_->vertical ? hh : w;
    const double vp_cross = self->state_->vertical ? w : hh;
    const double total_px = self->TotalContentExtent() * scale;
    const double vp_px = vp_main * scale;
    const double max_scroll = std::max(0.0, total_px - vp_px);
    h->scroll_px = std::clamp(h->scroll_px, 0.0, max_scroll);

    View::BeginUpdates();
    self->SyncViewportSlots(h->scroll_px / scale, vp_main, vp_cross);
    View::EndUpdates();
  };
  host->scroll_delta_fn = [](VirtualList* self, double delta_px) {
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<VirtualListWinHost*>(self->state_->platform_data);
    if (!h || !h->hwnd) {
      return;
    }
    h->scroll_px = std::max(0.0, h->scroll_px + delta_px);
    if (h->viewport_fn) {
      h->viewport_fn(self);
    }
  };
  if (impl.platform && impl.platform->hwnd) {
    host->hwnd = impl.platform->hwnd;
    SetWindowLongPtrW(host->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
  }
}

void VirtualList::DetachNativeList() {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (host) {
    if (host->hwnd) {
      SetWindowLongPtrW(host->hwnd, GWLP_USERDATA, 0);
    }
#ifdef NATIVEAPI_ENABLE_WINUI3
    if (host->xaml_scroll && host->view_changed_token.value != 0) {
      try {
        host->xaml_scroll.ViewChanged(host->view_changed_token);
      } catch (...) {
      }
      host->view_changed_token = {};
    }
    if (host->xaml_repeater) {
      try {
        host->xaml_repeater.ElementPrepared(host->prepared_token);
        host->xaml_repeater.ElementClearing(host->clearing_token);
        host->xaml_repeater.ItemsSource(nullptr);
      } catch (...) {
      }
    }
    if (host->xaml_factory) {
      host->xaml_factory->alloc_slot = nullptr;
      host->xaml_factory->on_teardown = nullptr;
      host->xaml_factory->slot_hosts = nullptr;
      host->xaml_factory->pool.clear();
    }
#endif
    delete host;
  }
  if (state_) {
    state_->platform_data = nullptr;
  }
}

void VirtualList::RefreshNativeList(bool reload_all) {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_repeater && host->xaml_layout && host->xaml_scroll) {
    // During ElementPrepared, SetSlotExtent only updates the single prepared border
    // right after NotifyBindSlot returns; skip the O(K) RefreshNativeList sweep unless
    // structural list properties changed.
    if (!reload_all && host->xaml_preparing_slot && host->xaml_item_count == state_->item_count &&
        host->xaml_vertical == state_->vertical &&
        host->xaml_applied_spacing == state_->spacing) {
      return;
    }
    try {
      namespace C = winrt::Microsoft::UI::Xaml::Controls;
      const bool orientation_changed =
          !host->xaml_layout_initialized || host->xaml_applied_vertical != state_->vertical;
      if (orientation_changed) {
        host->xaml_layout.Orientation(state_->vertical ? C::Orientation::Vertical
                                                       : C::Orientation::Horizontal);
        host->xaml_scroll.VerticalScrollBarVisibility(
            state_->vertical ? C::ScrollBarVisibility::Auto : C::ScrollBarVisibility::Disabled);
        host->xaml_scroll.HorizontalScrollBarVisibility(
            state_->vertical ? C::ScrollBarVisibility::Disabled : C::ScrollBarVisibility::Auto);
        host->xaml_scroll.VerticalScrollMode(
            state_->vertical ? C::ScrollMode::Auto : C::ScrollMode::Disabled);
        host->xaml_scroll.HorizontalScrollMode(
            state_->vertical ? C::ScrollMode::Disabled : C::ScrollMode::Auto);
        host->xaml_applied_vertical = state_->vertical;
        host->xaml_layout_initialized = true;
        host->xaml_slot_extents.clear();
      }
      if (host->xaml_applied_spacing != state_->spacing) {
        host->xaml_layout.Spacing(state_->spacing);
        host->xaml_applied_spacing = state_->spacing;
      }
      // Update only active slot hosts whose extent actually changed.
      for (const auto& [slot_id, rec] : state_->slots) {
        if (!rec.active || rec.row_index < 0) continue;
        auto it = host->xaml_slot_hosts.find(slot_id);
        if (it == host->xaml_slot_hosts.end()) continue;
        const double extent = ExtentForRow(rec.row_index);
        auto ext_it = host->xaml_slot_extents.find(slot_id);
        if (ext_it != host->xaml_slot_extents.end() && std::fabs(ext_it->second - extent) <= 1e-4) {
          continue;
        }
        if (state_->vertical) {
          it->second.Height(extent);
          it->second.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::WidthProperty());
        } else {
          it->second.Width(extent);
          it->second.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::HeightProperty());
        }
        host->xaml_slot_extents[slot_id] = extent;
      }
      const bool needs_source_reset =
          reload_all || host->xaml_item_count != state_->item_count ||
          host->xaml_vertical != state_->vertical;
      if (needs_source_reset) {
        if (reload_all || host->xaml_vertical != state_->vertical) {
          host->xaml_slot_extents.clear();
          host->xaml_repeater.ItemsSource(nullptr);
        }
        host->xaml_item_count = state_->item_count;
        host->xaml_vertical = state_->vertical;
        auto source = winrt::make<VirtualIndexVector>(static_cast<uint32_t>(state_->item_count));
        host->xaml_repeater.ItemsSource(source);
      }
    } catch (...) {
    }
    return;
  }
#endif
  if (host->hwnd) {
    if (reload_all) {
      std::vector<int64_t> active_ids;
      for (const auto& [slot_id, rec] : state_->slots) {
        if (rec.active) {
          active_ids.push_back(slot_id);
        }
      }
      for (int64_t slot_id : active_ids) {
        auto it = state_->slots.find(slot_id);
        if (it == state_->slots.end()) {
          continue;
        }
        it->second.active = false;
        it->second.row_index = -1;
        NativePositionSlotView(slot_id, Rectangle{0.0, 0.0, 0.0, 0.0}, false);
        NotifyRecycleSlot(slot_id);
        state_->free_slots.push_back(slot_id);
      }
    }
    if (host->viewport_fn) {
      host->viewport_fn(this);
    }
  }
}

void VirtualList::NativeAttachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_repeater && child_impl.platform && child_impl.platform->xaml &&
      child_impl.native) {
    auto it = host->xaml_slot_hosts.find(slot_id);
    if (it != host->xaml_slot_hosts.end()) {
      try {
        winrt::Windows::Foundation::IInspectable unk;
        winrt::copy_from_abi(unk, child_impl.native);
        if (auto elem = unk.try_as<winrt::Microsoft::UI::Xaml::UIElement>()) {
          if (auto prev = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetParent(elem)) {
            if (auto prev_border = prev.try_as<winrt::Microsoft::UI::Xaml::Controls::Border>();
                prev_border && prev_border != it->second) {
              prev_border.Child(nullptr);
            } else if (auto prev_panel = prev.try_as<winrt::Microsoft::UI::Xaml::Controls::Panel>()) {
              uint32_t idx = 0;
              if (prev_panel.Children().IndexOf(elem, idx)) {
                prev_panel.Children().RemoveAt(idx);
              }
            }
          }
          if (auto fe = elem.try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>()) {
            fe.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::WidthProperty());
            fe.ClearValue(winrt::Microsoft::UI::Xaml::FrameworkElement::HeightProperty());
            fe.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
            fe.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Stretch);
          }
          it->second.Child(elem);
        }
      } catch (...) {
      }
    }
    return;
  }
#endif
  (void)slot_id;
  if (host->hwnd && child_impl.platform && child_impl.platform->hwnd) {
    const double old_scale = ScaleFor(child_impl.platform->hwnd);
    SetParent(child_impl.platform->hwnd, host->hwnd);
    if (std::fabs(ScaleFor(child_impl.platform->hwnd) - old_scale) > 1e-4) {
      child_impl.platform->RefreshFontsRecursive();
    }
    child_impl.platform->HookParent();
  }
}

void VirtualList::NativeDetachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host && host->xaml_repeater) {
    auto it = host->xaml_slot_hosts.find(slot_id);
    if (it != host->xaml_slot_hosts.end()) {
      try {
        it->second.Child(nullptr);
      } catch (...) {
      }
    }
    return;
  }
#endif
  (void)slot_id;
  (void)host;
  if (!content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
  if (child_impl.platform && child_impl.platform->hwnd) {
    child_impl.platform->UnhookParent();
    InvalidateOpaqueAncestor(child_impl.platform->hwnd);
    ShowWindow(child_impl.platform->hwnd, SW_HIDE);
    SetParent(child_impl.platform->hwnd, WindowMessageDispatcher::GetInstance().GetHostWindow());
  }
}

void VirtualList::NativePositionSlotView(int64_t slot_id, Rectangle frame, bool visible) {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_repeater) {
    auto it = host->xaml_slot_hosts.find(slot_id);
    if (it != host->xaml_slot_hosts.end() && visible) {
      try {
        const double target_extent = state_->vertical ? frame.height : frame.width;
        auto ext_it = host->xaml_slot_extents.find(slot_id);
        if (ext_it == host->xaml_slot_extents.end() ||
            std::fabs(ext_it->second - target_extent) > 1e-4) {
          if (state_->vertical) {
            it->second.Height(target_extent);
          } else {
            it->second.Width(target_extent);
          }
          host->xaml_slot_extents[slot_id] = target_extent;
        }
      } catch (...) {
      }
    }
    return;
  }
#endif
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end() || !it->second.content_view || !host->hwnd) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*it->second.content_view);
  if (!child_impl.platform || !child_impl.platform->hwnd) {
    return;
  }
  if (!visible) {
    child_impl.SetNativeVisible(false);
    return;
  }
  const double scale = ScaleFor(host->hwnd);
  const double offset_logical = host->scroll_px / scale;
  Rectangle shifted = frame;
  if (state_->vertical) {
    shifted.y -= offset_logical;
  } else {
    shifted.x -= offset_logical;
  }
  it->second.content_view->SetFrame(shifted);
  child_impl.SetNativeVisible(true);
}

void VirtualList::NativeScrollToIndex(int index, double target_offset, bool animated) {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_scroll) {
    try {
      (void)index;
      if (state_->vertical) {
        host->xaml_scroll.ChangeView(nullptr, target_offset, nullptr, !animated);
      } else {
        host->xaml_scroll.ChangeView(target_offset, nullptr, nullptr, !animated);
      }
    } catch (...) {
    }
    return;
  }
#endif
  (void)index;
  (void)animated;
  if (host->hwnd) {
    const double scale = ScaleFor(host->hwnd);
    host->scroll_px = std::max(0.0, target_offset * scale);
    if (host->viewport_fn) {
      host->viewport_fn(this);
    }
  }
}

Point VirtualList::NativeGetScrollOffset() const {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !state_) {
    return Point{0.0, 0.0};
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_scroll) {
    try {
      return Point{(std::max)(0.0, host->xaml_scroll.HorizontalOffset()),
                   (std::max)(0.0, host->xaml_scroll.VerticalOffset())};
    } catch (...) {
      return state_->scroll_offset_point;
    }
  }
#endif
  if (host->hwnd) {
    const double scale = ScaleFor(host->hwnd);
    const double offset = (std::max)(0.0, host->scroll_px / scale);
    return state_->vertical ? Point{0.0, offset} : Point{offset, 0.0};
  }
  return state_->scroll_offset_point;
}

Rectangle VirtualList::NativeGetSlotFrame(int64_t slot_id) const {
  auto* host = static_cast<VirtualListWinHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !state_) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  auto slot_it = state_->slots.find(slot_id);
  if (slot_it == state_->slots.end() || !slot_it->second.active || slot_it->second.row_index < 0) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host->xaml_scroll && host->xaml_repeater) {
    auto it = host->xaml_slot_hosts.find(slot_id);
    if (it != host->xaml_slot_hosts.end()) {
      try {
        auto border = it->second;
        const double w = border.ActualWidth();
        const double h = border.ActualHeight();
        if (w > 0.0 || h > 0.0) {
          auto transform = border.TransformToVisual(host->xaml_scroll);
          auto pt = transform.TransformPoint(winrt::Windows::Foundation::Point{0.0f, 0.0f});
          if (std::isfinite(pt.X) && std::isfinite(pt.Y)) {
            return Rectangle{static_cast<double>(pt.X), static_cast<double>(pt.Y), w, h};
          }
        }
      } catch (...) {
      }
    }
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
#endif
  const Point scroll = NativeGetScrollOffset();
  const double pos = OffsetForRow(slot_it->second.row_index);
  const double extent = ExtentForRow(slot_it->second.row_index);
  return state_->vertical
             ? Rectangle{-scroll.x, pos - scroll.y, state_->viewport_cross, extent}
             : Rectangle{pos - scroll.x, -scroll.y, extent, state_->viewport_cross};
}

}  // namespace nativeapi
