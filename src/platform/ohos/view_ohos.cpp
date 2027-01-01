#include <arkui/drawable_descriptor.h>
#include <arkui/native_node_napi.h>
#include <dlfcn.h>
#include <native_drawing/drawing_font.h>
#include <native_drawing/drawing_font_collection.h>
#include <native_drawing/drawing_text_declaration.h>
#include <native_drawing/drawing_text_typography.h>
#if __has_include(<native_drawing/drawing_text_font_descriptor.h>)
#include <native_drawing/drawing_text_font_descriptor.h>
#define NATIVEAPI_OHOS_HAS_FONT_DESCRIPTOR 1
#else
#define NATIVEAPI_OHOS_HAS_FONT_DESCRIPTOR 0
#endif
#include <window_manager/oh_display_manager.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>
#include "../../foundation/dispatcher.h"
#include "../../foundation/dispatcher_common.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../view_impl.h"
#include "../../window_manager.h"
#include "display_ohos.h"
#include "ohos_arkui.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_text_metrics.h"
#include "ohos_views.h"

namespace nativeapi {

namespace detail {
void InvalidateViewTextMetricsCache();
}  // namespace detail

// Shared layout batching; this backend schedules painting itself (or is a stub).
bool View::Impl::RequestNativeUpdate() { return PostUpdate(); }

void View::Impl::BeginNativeUpdates() {}
void View::Impl::EndNativeUpdates(bool) {}

ViewFrameStage View::Impl::GetGuaranteedNativeFrameStage() const {
  return View::IsSupported() ? ViewFrameStage::LayoutCommitted : ViewFrameStage::None;
}

ViewFrameNotificationStatus View::Impl::QueryNativeFrameWindowState() const {
  if (!View::IsSupported() || !native) {
    return ViewFrameNotificationStatus::Unsupported;
  }
  auto w = owner ? owner->GetWindow() : nullptr;
  auto state = w ? ohos::FindWindowState(w->GetNativeObject()) : nullptr;
  if (!w || !state || !state->alive || state->destroying) {
    return ViewFrameNotificationStatus::WindowClosed;
  }
  if (w->IsMinimized()) {
    return ViewFrameNotificationStatus::WindowMinimized;
  }
  if (!w->IsVisible()) {
    return ViewFrameNotificationStatus::WindowHidden;
  }
  return ViewFrameNotificationStatus::Completed;
}

void View::Impl::BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage requested_stage) {
  const ViewFrameNotificationStatus state = QueryNativeFrameWindowState();
  if (state != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, state);
    return;
  }
  if (requested_stage == ViewFrameStage::LayoutCommitted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }
  // ArkUI C NDK does not expose a public paint/presentation completion signal.
  CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                           ViewFrameNotificationStatus::Unsupported);
}

void View::Impl::CancelNativeFrameFence() {}
namespace {
using Impl = ViewInternal::Impl;
using ohos::NodeApi;
using ohos::NodeFloat;
using ohos::NodeInt;
using ohos::NodeText;
using ohos::NodeTextValue;
bool Main() {
  return dispatcher_internal::IsMainThreadByCapturedId() && ohos::IsInitialized();
}
ArkUI_NodeHandle Node(const Impl& impl) {
  return static_cast<ArkUI_NodeHandle>(impl.native);
}
std::map<uintptr_t, Impl*> callbacks;
std::set<napi_env> environments;
uintptr_t next_token = 0;
int teardown_depth = 0;
void Cleanup(void* data);
ArkUI_NodeHandle Create(ArkUI_NodeType type) {
  ArkUI_NodeHandle node = nullptr;
  if (Main())
    ohos::WithUiContext(nullptr, [&] {
      if (NodeApi())
        node = NodeApi()->createNode(type);
    });
  return node;
}
int Int(ArkUI_NodeHandle node, ArkUI_NodeAttributeType attr, int fallback = 0) {
  if (!Main() || !node || !NodeApi())
    return fallback;
  const auto* item = NodeApi()->getAttribute(node, attr);
  return item && item->value && item->size ? item->value[0].i32 : fallback;
}
float Float(ArkUI_NodeHandle node, ArkUI_NodeAttributeType attr) {
  if (!Main() || !node || !NodeApi())
    return 0;
  const auto* item = NodeApi()->getAttribute(node, attr);
  return item && item->value && item->size ? item->value[0].f32 : 0;
}
void ColorAttribute(ArkUI_NodeHandle node, ArkUI_NodeAttributeType attr, Color color) {
  if (!Main() || !node || !NodeApi())
    return;
  if (!color.a) {
    NodeApi()->resetAttribute(node, attr);
    return;
  }
  ArkUI_NumberValue value{};
  value.u32 = color.ToARGB();
  ArkUI_AttributeItem item{&value, 1, nullptr, nullptr};
  NodeApi()->setAttribute(node, attr, &item);
}
}  // namespace
struct View::Impl::Platform {
  napi_env env = nullptr;
  uintptr_t token = 0;
  ArkUI_NodeType type = ARKUI_NODE_STACK;
  bool listening = false, resize = false;
  std::string last_text;
  static ArkUI_NodeAttributeType TextAttribute(bool multiline) {
    return multiline ? NODE_TEXT_AREA_TEXT : NODE_TEXT_INPUT_TEXT;
  }
  static ArkUI_NodeAttributeType PlaceholderAttribute(bool multiline) {
    return multiline ? NODE_TEXT_AREA_PLACEHOLDER : NODE_TEXT_INPUT_PLACEHOLDER;
  }
  Rectangle applied_frame{};
  ArkUI_DrawableDescriptor* drawable = nullptr;
  ArkUI_NodeContentHandle content = nullptr;
  napi_ref content_ref = nullptr;
  napi_ref tooltip_host = nullptr;  // Mounted root only.
  bool tooltip_hovered = false;
  ArkUI_NodeHandle receiver_node = nullptr;
  std::weak_ptr<ohos::WindowState> tooltip_window;
  static bool TooltipEligible(Impl& impl) {
    if (!Main() || !impl.native || !impl.platform->tooltip_hovered || !impl.tooltip || impl.tooltip->empty())
      return false;
    auto window = impl.owner->GetWindow();
    auto state = window ? ohos::FindWindowState(window->GetNativeObject()) : nullptr;
    if (!state || !state->alive || state->destroying || !window->IsVisible() || !state->content_view)
      return false;
    auto& root = ViewInternal::Of(*state->content_view);
    if (!root.platform->content || !root.platform->tooltip_host)
      return false;
    for (auto view = impl.owner; view;) {
      if (!view->IsVisible() || !view->IsEnabled()) return false;
      auto parent = view->GetParent();
      view = parent.get();
    }
    return true;
  }
  void HideTooltip(bool reset_hover = false) try {
    if (reset_hover) tooltip_hovered = false;
    auto state = tooltip_window.lock();
    tooltip_window.reset();
    if (!state || !state->alive || !state->content_view || state->env != env) return;
    auto& root = ViewInternal::Of(*state->content_view);
    if (root.platform->tooltip_host) {
      napi_value host = nullptr, ignored = nullptr;
      if (napi_get_reference_value(env, root.platform->tooltip_host, &host) == napi_ok)
        ohos::js::Call(env, host, "hide", {ohos::Number(env, token)}, ignored);
    }
  } catch (...) {
    tooltip_hovered = false;
    tooltip_window.reset();
  }
  static void HideTooltips(Impl& impl, bool notify = true) {
    if (notify) impl.platform->HideTooltip(true);
    else { impl.platform->tooltip_hovered = false; impl.platform->tooltip_window.reset(); }
    for (const auto& child : impl.subviews) HideTooltips(ViewInternal::Of(*child), notify);
  }
  void ShowTooltip(Impl& impl) {
    HideTooltip();
    if (!TooltipEligible(impl)) return;
    auto window = impl.owner->GetWindow();
    auto state = ohos::FindWindowState(window->GetNativeObject());
    auto& root = ViewInternal::Of(*state->content_view);
    const auto unique_id = ohos::NodeUniqueId(Node(impl));
    napi_value host = nullptr, validate = nullptr, ignored = nullptr;
    if (unique_id < 0 ||
        napi_get_reference_value(env, root.platform->tooltip_host, &host) != napi_ok ||
        napi_create_function(env, "nativeapi.tooltip.valid", NAPI_AUTO_LENGTH,
          [](napi_env env, napi_callback_info info) -> napi_value {
            void* data = nullptr;
            napi_get_cb_info(env, info, nullptr, nullptr, nullptr, &data);
            const auto found = callbacks.find(reinterpret_cast<uintptr_t>(data));
            bool valid = false;
            try { valid = found != callbacks.end() && TooltipEligible(*found->second); } catch (...) {}
            napi_value result = nullptr; napi_get_boolean(env, valid, &result); return result;
          }, reinterpret_cast<void*>(token), &validate) != napi_ok)
      return;
    tooltip_window = state;
    ohos::js::Call(env, host, "show", {ohos::Number(env, token), ohos::Number(env, unique_id),
      ohos::String(env, *impl.tooltip), validate}, ignored);
  }
  static void Event(ArkUI_NodeEvent* event) {
    if (teardown_depth)
      return;
    // Per-node receivers also see events registered by other modules on this
    // node. User-data tokens and target IDs are only local to their registrant.
    const auto type = OH_ArkUI_NodeEvent_GetEventType(event);
    if (type != NODE_ON_FOCUS && type != NODE_ON_BLUR && type != NODE_ON_CLICK &&
        type != NODE_ON_SIZE_CHANGE && type != NODE_ON_HOVER && type != NODE_TEXT_AREA_ON_CHANGE &&
        type != NODE_TEXT_INPUT_ON_CHANGE && type != NODE_TEXT_AREA_ON_SUBMIT &&
        type != NODE_TEXT_INPUT_ON_SUBMIT && type != NODE_TEXT_AREA_ON_WILL_INSERT &&
        type != NODE_TEXT_INPUT_ON_WILL_INSERT && type != NODE_TEXT_AREA_ON_WILL_DELETE &&
        type != NODE_TEXT_INPUT_ON_WILL_DELETE)
      return;
    auto found = callbacks.find(reinterpret_cast<uintptr_t>(OH_ArkUI_NodeEvent_GetUserData(event)));
    if (found == callbacks.end())
      return;
    auto* impl = found->second;
    // A queued event from a replaced TextInput must not mutate the new node's
    // hover or text state even though the View and its callback token survive.
    if (OH_ArkUI_NodeEvent_GetNodeHandle(event) != Node(*impl))
      return;
    // Listeners may drop the last external reference during synchronous emission.
    auto keep = impl->owner->weak_from_this().lock();
    const int target = OH_ArkUI_NodeEvent_GetTargetId(event);
    if (type == NODE_ON_HOVER && target == 9) {
      const auto* data = OH_ArkUI_NodeEvent_GetNodeComponentEvent(event);
      impl->platform->tooltip_hovered = data && data->data[0].i32 != 0;
      try {
        if (impl->platform->tooltip_hovered) impl->platform->ShowTooltip(*impl);
        else impl->platform->HideTooltip();
      } catch (...) { impl->platform->tooltip_hovered = false; }
      if (impl->platform->listening) impl->NotifyInteractionStateChanged();
      return;
    }
    if (target == 7 || target == 8) {
      ArkUI_NumberValue value{};
      value.i32 = impl->editable;
      OH_ArkUI_NodeEvent_SetReturnNumberValue(event, &value, 1);
      return;
    }
    if (target == 4) {
      auto& p = *impl->platform;
      auto text = NodeTextValue(Node(*impl), Platform::TextAttribute(impl->multiline));
      if (text == p.last_text)
        return;
      p.last_text = text;
      if (p.listening)
        impl->Emit(TextFieldChangedEvent(impl->id, text));
      return;
    }
    if (target == 6) {
      if (impl->platform->resize)
        impl->OnNativeResized();
      return;
    }
    if (!impl->platform->listening)
      return;
    switch (target) {
      case 1:
        impl->Emit(ViewFocusedEvent(impl->id));
        impl->NotifyInteractionStateChanged();
        break;
      case 2:
        impl->Emit(ViewBlurredEvent(impl->id));
        impl->NotifyInteractionStateChanged();
        break;
      case 3:
        impl->Emit(ButtonClickedEvent(impl->id));
        break;
      case 5:
        if (!impl->multiline)
          impl->Emit(TextFieldSubmittedEvent(impl->id));
        break;
    }
  }
  void HookTooltip(Impl& impl) {
    if (!impl.native || receiver_node == Node(impl)) return;
    receiver_node = Node(impl);
    NodeApi()->addNodeEventReceiver(Node(impl), Event);
    NodeApi()->registerNodeEvent(Node(impl), NODE_ON_HOVER, 9, reinterpret_cast<void*>(token));
  }
  void Hook(Impl& impl) {
    auto node = Node(impl);
    if (!node)
      return;
    HookTooltip(impl);
    NodeApi()->registerNodeEvent(node, NODE_ON_FOCUS, 1, reinterpret_cast<void*>(token));
    NodeApi()->registerNodeEvent(node, NODE_ON_BLUR, 2, reinterpret_cast<void*>(token));
    if (type == ARKUI_NODE_BUTTON)
      NodeApi()->registerNodeEvent(node, NODE_ON_CLICK, 3, reinterpret_cast<void*>(token));
  }
  void HookText(Impl& impl) {
    auto node = Node(impl);
    if (!node)
      return;
    const auto data = reinterpret_cast<void*>(token);
    NodeApi()->registerNodeEvent(
        node, impl.multiline ? NODE_TEXT_AREA_ON_CHANGE : NODE_TEXT_INPUT_ON_CHANGE, 4, data);
    NodeApi()->registerNodeEvent(
        node, impl.multiline ? NODE_TEXT_AREA_ON_SUBMIT : NODE_TEXT_INPUT_ON_SUBMIT, 5, data);
    NodeApi()->registerNodeEvent(
        node, impl.multiline ? NODE_TEXT_AREA_ON_WILL_INSERT : NODE_TEXT_INPUT_ON_WILL_INSERT, 7,
        data);
    NodeApi()->registerNodeEvent(
        node, impl.multiline ? NODE_TEXT_AREA_ON_WILL_DELETE : NODE_TEXT_INPUT_ON_WILL_DELETE, 8,
        data);
  }
  void DisposeTooltipHost(bool notify = true) {
    if (tooltip_host && env) {
      napi_value host = nullptr, ignored = nullptr;
      if (notify && napi_get_reference_value(env, tooltip_host, &host) == napi_ok)
        ohos::js::Call(env, host, "dispose", {}, ignored);
      napi_delete_reference(env, tooltip_host);
      tooltip_host = nullptr;
    }
  }
  void Unmount(Impl& impl, bool notify = true) {
    HideTooltips(impl, notify);
    DisposeTooltipHost(notify);
    if (content && impl.native)
      OH_ArkUI_NodeContent_RemoveNode(content, Node(impl));
    content = nullptr;
    if (content_ref && env)
      napi_delete_reference(env, content_ref);
    content_ref = nullptr;
  }
  void Dispose(Impl& impl) {
    HideTooltip(true);
    ++teardown_depth;
    Unmount(impl);
    if (impl.native && NodeApi()) {
      NodeApi()->removeNodeEventReceiver(Node(impl), Event);
      for (auto& child : impl.subviews) {
        auto& c = ViewInternal::Of(*child);
        if (c.native)
          NodeApi()->removeChild(Node(impl), Node(c));
      }
      if (impl.owned)
        NodeApi()->disposeNode(Node(impl));
    }
    impl.native = nullptr;
    if (drawable)
      OH_ArkUI_DrawableDescriptor_Dispose(drawable);
    drawable = nullptr;
    impl.image.reset();
    env = nullptr;
    --teardown_depth;
  }
};
namespace {
void Cleanup(void* data) {
  auto env = static_cast<napi_env>(data);
  // Unmount all slots before disposing nodes, independently of tree order.
  for (auto& entry : callbacks)
    if (entry.second->platform->env == env)
      entry.second->platform->Unmount(*entry.second, false);
  for (auto& entry : callbacks)
    if (entry.second->platform->env == env)
      entry.second->platform->Dispose(*entry.second);
  environments.erase(env);
}
void Control(Impl& impl, ArkUI_NodeType type) {
  impl.platform->type = type;
  impl.platform->Hook(impl);
}
}  // namespace
View::Impl::Impl(View* owner, void* value, bool owned)
    : owner(owner),
      native(value ? value : CreateNativeContainer()),
      owned(owned),
      requested_backend(View::GetDefaultBackend()),
      id(IdAllocator::Allocate<View>()),
      platform(std::make_unique<Platform>()) {
  if (!Main() || !native) {
    native = nullptr;
    return;
  }
  ohos::WithEnvironment([&](napi_env env) {
    if (!environments.count(env)) {
      if (napi_add_env_cleanup_hook(env, Cleanup, env) != napi_ok)
        return;
      environments.insert(env);
    }
    platform->env = env;
  });
  if (!platform->env) {
    if (owned)
      NodeApi()->disposeNode(Node(*this));
    native = nullptr;
    return;
  }
  platform->token = ++next_token;
  callbacks.emplace(platform->token, this);
  platform->type = static_cast<ArkUI_NodeType>(OH_ArkUI_NodeUtils_GetNodeType(Node(*this)));
  if (!value)
    NodeInt(Node(*this), NODE_STACK_ALIGN_CONTENT, ARKUI_ALIGNMENT_TOP_START);
  NodeText(Node(*this), NODE_ID, "nativeapi-view-" + std::to_string(id));
}
View::Impl::~Impl() {
  callbacks.erase(platform->token);
  if (Main())
    platform->Dispose(*this);
}
void* View::Impl::CreateNativeContainer() {
  return Create(ARKUI_NODE_STACK);
}
void View::Impl::SetNativeFrame(Rectangle r) {
  if (!Main() || !native || !std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.width) ||
      !std::isfinite(r.height) || r.width < 0 || r.height < 0)
    return;
  ArkUI_NumberValue values[2]{};
  values[0].f32 = r.x;
  values[1].f32 = r.y;
  ArkUI_AttributeItem item{values, 2, nullptr, nullptr};
  if (NodeApi()->setAttribute(Node(*this), NODE_POSITION, &item) == 0) {
    platform->applied_frame.x = r.x;
    platform->applied_frame.y = r.y;
  }
  NodeFloat(Node(*this), NODE_WIDTH, r.width);
  NodeFloat(Node(*this), NODE_HEIGHT, r.height);
}
Rectangle View::Impl::GetNativeFrame() const {
  if (!Main() || !native)
    return {};
  Rectangle result{platform->applied_frame.x, platform->applied_frame.y,
                   Float(Node(*this), NODE_WIDTH), Float(Node(*this), NODE_HEIGHT)};
  if (is_root) {
    ArkUI_IntSize size{};
    if (OH_ArkUI_NodeUtils_GetLayoutSize(Node(*this), &size) == 0) {
      double scale = 1;
      if (auto w = window.lock())
        scale = ohos::WindowScale(ohos::FindWindowState(w->GetNativeObject()));
      result.width = size.width / scale;
      result.height = size.height / scale;
    }
  } else if (!parent.expired()) {
    ArkUI_IntOffset offset{};
    if (OH_ArkUI_NodeUtils_GetLayoutPosition(Node(*this), &offset) == 0) {
      double scale = 1;
      if (auto w = owner->GetWindow())
        scale = ohos::WindowScale(ohos::FindWindowState(w->GetNativeObject()));
      result.x = offset.x / scale;
      result.y = offset.y / scale;
    }
  }
  return result;
}
Rectangle View::Impl::GetNativeBoundsInRoot(const Impl& root) const {
  if (!Main() || !native)
    return {};
  return AccumulateBoundsInRoot(root);
}
ViewDiagnostics View::Impl::GetNativeDiagnostics() const {
  ViewDiagnostics diag{};
  FillSharedDiagnosticsBase(diag);
  diag.backend_name = "ArkUI";
  if (!Main() || !native) {
    diag.valid = false;
    FinalizeDiagnostics(diag);
    return diag;
  }
  diag.valid = true;

  auto win = OwningWindow();
  diag.mounted = (win != nullptr);
  if (win) {
    const double scale = ohos::WindowScale(ohos::FindWindowState(win->GetNativeObject()));
    if (scale > 0.0 && std::isfinite(scale)) {
      diag.has_window_scale_factor = true;
      diag.window_scale_factor = scale;
    }
  }

  bool eff_visible = visible;
  for (View* cur = LogicalParent(); cur != nullptr; cur = ViewInternal::Of(*cur).LogicalParent()) {
    if (!ViewInternal::Of(*cur).visible) {
      eff_visible = false;
      break;
    }
  }
  diag.is_visible = eff_visible;

  diag.actual_frame = GetNativeFrame();
  diag.has_actual_frame = true;

  auto compute_in_root = [](const Impl& node) -> Rectangle {
    const Rectangle own = node.GetNativeFrame();
    if (node.is_root || !node.LogicalParent()) {
      return Rectangle{0.0, 0.0, own.width, own.height};
    }
    double x = own.x;
    double y = own.y;
    for (View* cur = node.LogicalParent(); cur != nullptr;) {
      const auto& ci = ViewInternal::Of(*cur);
      if (ci.is_root || !ci.LogicalParent()) {
        break;
      }
      const Rectangle cf = ci.GetNativeFrame();
      x += cf.x;
      y += cf.y;
      cur = ci.LogicalParent();
    }
    return Rectangle{x, y, own.width, own.height};
  };

  diag.bounds_in_root = compute_in_root(*this);
  diag.has_bounds_in_root = true;

  for (View* anc = LogicalParent(); anc != nullptr; anc = ViewInternal::Of(*anc).LogicalParent()) {
    const auto& ai = ViewInternal::Of(*anc);
    const Rectangle anc_rect = compute_in_root(ai);
    if (ai.is_scroll_viewport) {
      diag.inside_scroll_viewport = true;
      ++diag.scroll_viewport_depth;
      if (!diag.has_scroll_viewport_bounds) {
        diag.scroll_viewport_bounds_in_root = anc_rect;
        diag.has_scroll_viewport_bounds = true;
      } else {
        diag.scroll_viewport_bounds_in_root =
            IntersectRectangles(diag.scroll_viewport_bounds_in_root, anc_rect);
      }
    } else if (ai.clip_to_bounds || ai.is_root) {
      if (!diag.has_parent_clip_bounds) {
        diag.parent_clip_bounds_in_root = anc_rect;
        diag.has_parent_clip_bounds = true;
      } else {
        diag.parent_clip_bounds_in_root =
            IntersectRectangles(diag.parent_clip_bounds_in_root, anc_rect);
      }
    }
  }

  if (diag.has_parent_clip_bounds) {
    diag.clipped_by_parent = IsRectClippedBy(diag.bounds_in_root, diag.parent_clip_bounds_in_root);
  }
  if (diag.has_scroll_viewport_bounds) {
    diag.clipped_by_scroll_viewport =
        IsRectClippedBy(diag.bounds_in_root, diag.scroll_viewport_bounds_in_root);
  }
  Rectangle vis = diag.bounds_in_root;
  if (!diag.is_visible) {
    vis.width = 0.0;
    vis.height = 0.0;
  } else {
    if (diag.has_parent_clip_bounds) {
      vis = IntersectRectangles(vis, diag.parent_clip_bounds_in_root);
    }
    if (diag.has_scroll_viewport_bounds) {
      vis = IntersectRectangles(vis, diag.scroll_viewport_bounds_in_root);
    }
  }
  diag.visible_bounds_in_root = vis;
  diag.has_visible_bounds = true;

  const ArkUI_NodeType node_type = platform ? platform->type : ARKUI_NODE_STACK;
  if (node_type == ARKUI_NODE_TEXT || node_type == ARKUI_NODE_BUTTON ||
      node_type == ARKUI_NODE_TEXT_INPUT || node_type == ARKUI_NODE_TEXT_AREA) {
    diag.text.is_text_control = true;
    diag.text.is_secure = secure;
    if (font_family) {
      diag.text.requested_font_family = *font_family;
    }
    // Public ArkUI C NDK does not expose resolved font family, baselines,
    // tight ink bounds, or native line truncation; keep fields explicitly unavailable.
    diag.text.available = false;
  }

  FinalizeDiagnostics(diag);
  return diag;
}

namespace {

struct TextHostMetricsState {
  std::mutex mutex;
  bool config_hook_registered = false;
  uint64_t hooked_env_generation = 0;
  double observed_font_scale = 1.0;
  bool has_observed_font_scale = false;
  bool has_cached_fonts = false;
  ohos::UiHostLifecycleTracker host_tracker;
  std::unordered_map<std::string, std::string> installed_families_lower;
};

TextHostMetricsState& HostMetricsState() {
  static auto* state = new TextHostMetricsState();
  return *state;
}

void RefreshAllNodeTypography();

void EnsureTextHostHooks() {
  auto& state = HostMetricsState();
  const uint64_t current_gen = ohos::EnvironmentGeneration();
  bool need_config_hook = false;
  bool generation_changed = false;
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!state.config_hook_registered) {
      state.config_hook_registered = true;
      need_config_hook = true;
    }
    if (state.hooked_env_generation != current_gen) {
      state.hooked_env_generation = current_gen;
      generation_changed = true;
      if (current_gen == 0) {
        state.observed_font_scale = 1.0;
        state.has_observed_font_scale = false;
      }
      state.has_cached_fonts = false;
      state.installed_families_lower.clear();
    }
  }
  if (generation_changed) {
    detail::InvalidateViewTextMetricsCache();
  }
  if (need_config_hook) {
    ohos::AddConfigurationUpdateHandler([](napi_env env, napi_value new_config) {
      if (!env || !new_config) return;
      double font_scale = 0.0;
      if (ohos::js::DoubleProperty(env, new_config, "fontSizeScale", font_scale) &&
          std::isfinite(font_scale) && font_scale >= ohos::kMinValidScale &&
          font_scale <= ohos::kMaxValidScale) {
        auto& st = HostMetricsState();
        bool changed = false;
        {
          std::lock_guard<std::mutex> lock(st.mutex);
          changed = !st.has_observed_font_scale ||
                    std::abs(st.observed_font_scale - font_scale) > 1e-6;
          st.observed_font_scale = font_scale;
          st.has_observed_font_scale = true;
        }
        if (changed) {
          detail::InvalidateViewTextMetricsCache();
          RefreshAllNodeTypography();
        }
      } else {
        detail::InvalidateViewTextMetricsCache();
      }
    });
  }
  if (generation_changed && current_gen != 0) {
    ohos::AddEnvironmentCleanup(current_gen, [] {
      auto& st = HostMetricsState();
      {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.hooked_env_generation = 0;
        st.observed_font_scale = 1.0;
        st.has_observed_font_scale = false;
        st.has_cached_fonts = false;
        st.installed_families_lower.clear();
        st.host_tracker.Observe(false, 0, false);
      }
      detail::InvalidateViewTextMetricsCache();
    });
  }
}

ohos::UiHostState CurrentUiHostState(
    const std::shared_ptr<ohos::WindowState>& preferred_window = nullptr) {
  EnsureTextHostHooks();
  const bool initialized = ohos::IsInitialized();
  const uint64_t generation = ohos::EnvironmentGeneration();
  bool has_window = false;
  if (Main() && initialized && generation > 0) {
    auto state = preferred_window;
    if (!state) {
      auto host = WindowManager::GetInstance().GetCurrent();
      state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
    }
    has_window = (state && state->alive && !state->destroying);
  }
  auto& st = HostMetricsState();
  std::lock_guard<std::mutex> lock(st.mutex);
  return st.host_tracker.Observe(initialized, generation, has_window);
}

double QueryPrimaryDisplayDensity() {
  NativeDisplayManager_DisplayInfo* primary = nullptr;
  if (OH_NativeDisplayManager_CreatePrimaryDisplay(&primary) == DISPLAY_MANAGER_OK && primary) {
    ohos::DisplayInfo info(primary, OH_NativeDisplayManager_DestroyDisplay);
    return ohos::DisplayScale(*info);
  }
  return 1.0;
}

double QueryContextFontScale() {
  auto& st = HostMetricsState();
  {
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.has_observed_font_scale) {
      return st.observed_font_scale;
    }
  }
  double scale = 1.0;
  if (Main()) {
    ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value config = nullptr;
      double val = 0.0;
      if (ohos::js::Property(env, context, "config", config) &&
          ohos::js::DoubleProperty(env, config, "fontSizeScale", val) &&
          std::isfinite(val) && val >= ohos::kMinValidScale && val <= ohos::kMaxValidScale) {
        scale = val;
        std::lock_guard<std::mutex> lock(st.mutex);
        st.observed_font_scale = val;
        st.has_observed_font_scale = true;
      }
    });
  }
  return scale;
}

ohos::UnitScale QueryOhosUnitScale(
    const std::shared_ptr<ohos::WindowState>& preferred_window = nullptr) {
  const ohos::UiHostState host_state = CurrentUiHostState(preferred_window);
  const double fallback_density = QueryPrimaryDisplayDensity();

  if (!Main() || host_state == ohos::UiHostState::Destroyed) {
    return ohos::SanitizeUnitScale(fallback_density, 1.0);
  }

  const double fallback_font_scale = QueryContextFontScale();
  if (host_state != ohos::UiHostState::Active) {
    return ohos::SanitizeUnitScale(fallback_density, fallback_font_scale);
  }

  auto state = preferred_window;
  if (!state) {
    auto host = WindowManager::GetInstance().GetCurrent();
    state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
  }
  if (!state || !state->alive || state->destroying) {
    return ohos::SanitizeUnitScale(fallback_density, fallback_font_scale);
  }

  double vp_in_px = 0.0;
  double fp_in_px = 0.0;
  double win_density = fallback_density;
  ohos::UseWindow(state, [&] {
    win_density = ohos::WindowScale(state);
    napi_value ui_context = nullptr;
    if (!ohos::js::Call(state->env, ohos::WindowObject(state), "getUIContext", {}, ui_context)) {
      return;
    }
    napi_value one = ohos::Number(state->env, 1.0);
    napi_value vp_val = nullptr;
    napi_value fp_val = nullptr;
    if (ohos::js::Call(state->env, ui_context, "vp2px", {one}, vp_val) && vp_val) {
      napi_get_value_double(state->env, vp_val, &vp_in_px);
    }
    if (ohos::js::Call(state->env, ui_context, "fp2px", {one}, fp_val) && fp_val) {
      napi_get_value_double(state->env, fp_val, &fp_in_px);
    }
  });

  const auto resolved =
      ohos::DeriveUnitScaleFromUiContextRatios(vp_in_px, fp_in_px, win_density, fallback_font_scale);
  {
    auto& st = HostMetricsState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (std::isfinite(resolved.font_scale) && resolved.font_scale >= ohos::kMinValidScale &&
        resolved.font_scale <= ohos::kMaxValidScale) {
      st.observed_font_scale = resolved.font_scale;
      st.has_observed_font_scale = true;
    }
  }
  return resolved;
}

// Resolve OH_Drawing_* dynamically via dlopen/dlsym so libnativeapi links
// cleanly even when native_drawing is not listed in CMake target_link_libraries,
// and degrades gracefully on older API levels or headless runtimes.
template <typename Fn>
void ResolveOhDrawingSymbol(void* lib, const char* name, Fn& out) {
  void* sym = dlsym(RTLD_DEFAULT, name);
  if (!sym && lib) {
    sym = dlsym(lib, name);
  }
  out = reinterpret_cast<Fn>(sym);
}

struct OhDrawingApi {
  void* lib = nullptr;
  decltype(&OH_Drawing_CreateSharedFontCollection) create_shared_font_collection = nullptr;
  decltype(&OH_Drawing_CreateFontCollection) create_font_collection = nullptr;
  decltype(&OH_Drawing_CreateTypographyStyle) create_typography_style = nullptr;
  decltype(&OH_Drawing_DestroyTypographyStyle) destroy_typography_style = nullptr;
  decltype(&OH_Drawing_CreateTextStyle) create_text_style = nullptr;
  decltype(&OH_Drawing_DestroyTextStyle) destroy_text_style = nullptr;
  decltype(&OH_Drawing_SetTypographyTextWordBreakType) set_typo_word_break = nullptr;
  decltype(&OH_Drawing_SetTypographyTextAlign) set_typo_align = nullptr;
  decltype(&OH_Drawing_SetTypographyTextMaxLines) set_typo_max_lines = nullptr;
  decltype(&OH_Drawing_SetTypographyTextEllipsis) set_typo_ellipsis = nullptr;
  decltype(&OH_Drawing_SetTypographyTextEllipsisModal) set_typo_ellipsis_modal = nullptr;
  decltype(&OH_Drawing_SetTypographyTextUseLineStyle) set_typo_use_line_style = nullptr;
  decltype(&OH_Drawing_SetTypographyTextLineStyleFontSize) set_typo_line_style_font_size = nullptr;
  decltype(&OH_Drawing_SetTypographyTextLineStyleFontHeight) set_typo_line_style_font_height =
      nullptr;
  decltype(&OH_Drawing_SetTypographyTextLineStyleOnly) set_typo_line_style_only = nullptr;
  decltype(&OH_Drawing_SetTypographyTextLineStyleHalfLeading) set_typo_line_style_half_leading =
      nullptr;
  decltype(&OH_Drawing_SetTextStyleFontSize) set_text_font_size = nullptr;
  decltype(&OH_Drawing_SetTextStyleFontWeight) set_text_font_weight = nullptr;
  decltype(&OH_Drawing_SetTextStyleFontStyle) set_text_font_style = nullptr;
  decltype(&OH_Drawing_SetTextStyleFontFamilies) set_text_font_families = nullptr;
  decltype(&OH_Drawing_SetTextStyleLetterSpacing) set_text_letter_spacing = nullptr;
  decltype(&OH_Drawing_SetTextStyleFontHeight) set_text_font_height = nullptr;
  decltype(&OH_Drawing_SetTextStyleHalfLeading) set_text_half_leading = nullptr;
  decltype(&OH_Drawing_CreateTypographyHandler) create_handler = nullptr;
  decltype(&OH_Drawing_DestroyTypographyHandler) destroy_handler = nullptr;
  decltype(&OH_Drawing_TypographyHandlerPushTextStyle) push_text_style = nullptr;
  decltype(&OH_Drawing_TypographyHandlerPopTextStyle) pop_text_style = nullptr;
  decltype(&OH_Drawing_TypographyHandlerAddText) add_text = nullptr;
  decltype(&OH_Drawing_CreateTypography) create_typography = nullptr;
  decltype(&OH_Drawing_DestroyTypography) destroy_typography = nullptr;
  decltype(&OH_Drawing_TypographyLayout) layout = nullptr;
  decltype(&OH_Drawing_TypographyGetLineCount) get_line_count = nullptr;
  decltype(&OH_Drawing_TypographyGetLongestLine) get_longest_line = nullptr;
  decltype(&OH_Drawing_TypographyGetHeight) get_height = nullptr;
  decltype(&OH_Drawing_TypographyDidExceedMaxLines) did_exceed_max_lines = nullptr;
  decltype(&OH_Drawing_TypographyGetAlphabeticBaseline) get_alphabetic_baseline = nullptr;
  decltype(&OH_Drawing_TypographyGetLineMetricsAt) get_line_metrics_at = nullptr;

  bool CoreReady() const {
    return (create_shared_font_collection || create_font_collection) && create_typography_style &&
           destroy_typography_style && create_text_style && destroy_text_style &&
           set_text_font_size && set_text_font_weight && set_text_font_style &&
           set_text_font_families && create_handler && destroy_handler && push_text_style &&
           add_text && create_typography && destroy_typography && layout && get_longest_line &&
           get_height;
  }
};

const OhDrawingApi& OhDrawing() {
  static const OhDrawingApi api = []() {
    OhDrawingApi a{};
    a.lib = dlopen("libnative_drawing.so", RTLD_LAZY | RTLD_LOCAL);
    if (!a.lib) {
      a.lib = dlopen("lib2d_graphics.z.so", RTLD_LAZY | RTLD_LOCAL);
    }
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateSharedFontCollection",
                           a.create_shared_font_collection);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateFontCollection", a.create_font_collection);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateTypographyStyle", a.create_typography_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_DestroyTypographyStyle", a.destroy_typography_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateTextStyle", a.create_text_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_DestroyTextStyle", a.destroy_text_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextWordBreakType",
                           a.set_typo_word_break);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextAlign", a.set_typo_align);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextMaxLines", a.set_typo_max_lines);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextEllipsis", a.set_typo_ellipsis);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextEllipsisModal",
                           a.set_typo_ellipsis_modal);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextUseLineStyle",
                           a.set_typo_use_line_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextLineStyleFontSize",
                           a.set_typo_line_style_font_size);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextLineStyleFontHeight",
                           a.set_typo_line_style_font_height);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextLineStyleOnly",
                           a.set_typo_line_style_only);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTypographyTextLineStyleHalfLeading",
                           a.set_typo_line_style_half_leading);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleFontSize", a.set_text_font_size);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleFontWeight", a.set_text_font_weight);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleFontStyle", a.set_text_font_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleFontFamilies", a.set_text_font_families);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleLetterSpacing", a.set_text_letter_spacing);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleFontHeight", a.set_text_font_height);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_SetTextStyleHalfLeading", a.set_text_half_leading);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateTypographyHandler", a.create_handler);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_DestroyTypographyHandler", a.destroy_handler);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyHandlerPushTextStyle", a.push_text_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyHandlerPopTextStyle", a.pop_text_style);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyHandlerAddText", a.add_text);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_CreateTypography", a.create_typography);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_DestroyTypography", a.destroy_typography);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyLayout", a.layout);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyGetLineCount", a.get_line_count);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyGetLongestLine", a.get_longest_line);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyGetHeight", a.get_height);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyDidExceedMaxLines", a.did_exceed_max_lines);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyGetAlphabeticBaseline",
                           a.get_alphabetic_baseline);
    ResolveOhDrawingSymbol(a.lib, "OH_Drawing_TypographyGetLineMetricsAt", a.get_line_metrics_at);
    if (!a.CoreReady()) {
      NATIVEAPI_LOG_WARN("View",
                         "OH_Drawing typography symbols unavailable; native text measurement "
                         "will fall back to ArkUI MeasureUtils or deterministic fallback");
    }
    return a;
  }();
  return api;
}

OH_Drawing_FontCollection* SharedOhDrawingFontCollection() {
  static OH_Drawing_FontCollection* collection = []() -> OH_Drawing_FontCollection* {
    const auto& api = OhDrawing();
    if (!api.CoreReady()) {
      return nullptr;
    }
    if (api.create_shared_font_collection) {
      if (OH_Drawing_FontCollection* shared = api.create_shared_font_collection()) {
        return shared;
      }
    }
    if (api.create_font_collection) {
      return api.create_font_collection();
    }
    return nullptr;
  }();
  return collection;
}

int ToOhDrawingFontWeight(int weight) {
  if (weight <= 150) return FONT_WEIGHT_100;
  if (weight <= 250) return FONT_WEIGHT_200;
  if (weight <= 350) return FONT_WEIGHT_300;
  if (weight <= 450) return FONT_WEIGHT_400;
  if (weight <= 550) return FONT_WEIGHT_500;
  if (weight <= 650) return FONT_WEIGHT_600;
  if (weight <= 750) return FONT_WEIGHT_700;
  if (weight <= 850) return FONT_WEIGHT_800;
  return FONT_WEIGHT_900;
}

int ToOhDrawingEllipsisModal(TextTruncationMode mode) {
  switch (NormalizeTextTruncationMode(mode)) {
    case TextTruncationMode::Head:
      return ELLIPSIS_MODAL_HEAD;
    case TextTruncationMode::Middle:
      return ELLIPSIS_MODAL_MIDDLE;
    case TextTruncationMode::Tail:
    case TextTruncationMode::None:
    default:
      return ELLIPSIS_MODAL_TAIL;
  }
}

void PopulateInstalledSystemFonts(std::unordered_map<std::string, std::string>& out_lower) {
#if NATIVEAPI_OHOS_HAS_FONT_DESCRIPTOR
  using GetNamesFn = OH_Drawing_Array* (*)(OH_Drawing_SystemFontType);
  using GetSizeFn = size_t (*)(OH_Drawing_Array*);
  using GetNameAtFn = const OH_Drawing_String* (*)(OH_Drawing_Array*, size_t);
  using GetDescFn =
      OH_Drawing_FontDescriptor* (*)(const OH_Drawing_String*, OH_Drawing_SystemFontType);
  using DestroyDescFn = void (*)(OH_Drawing_FontDescriptor*);
  using DestroyNamesFn = void (*)(OH_Drawing_Array*);

  static GetNamesFn get_names = nullptr;
  static GetSizeFn get_size = nullptr;
  static GetNameAtFn get_name_at = nullptr;
  static GetDescFn get_desc = nullptr;
  static DestroyDescFn destroy_desc = nullptr;
  static DestroyNamesFn destroy_names = nullptr;
  static const bool resolved = []() {
    void* lib = OhDrawing().lib;
    ResolveOhDrawingSymbol(lib, "OH_Drawing_GetSystemFontFullNamesByType", get_names);
    ResolveOhDrawingSymbol(lib, "OH_Drawing_GetDrawingArraySize", get_size);
    ResolveOhDrawingSymbol(lib, "OH_Drawing_GetSystemFontFullNameByIndex", get_name_at);
    ResolveOhDrawingSymbol(lib, "OH_Drawing_GetFontDescriptorByFullName", get_desc);
    ResolveOhDrawingSymbol(lib, "OH_Drawing_DestroyFontDescriptor", destroy_desc);
    ResolveOhDrawingSymbol(lib, "OH_Drawing_DestroySystemFontFullNames", destroy_names);
    return true;
  }();
  (void)resolved;

  if (get_names && get_size && get_name_at && get_desc && destroy_desc && destroy_names) {
    const auto all_fonts = static_cast<OH_Drawing_SystemFontType>(1);
    if (OH_Drawing_Array* names = get_names(all_fonts)) {
      const size_t count = get_size(names);
      for (size_t i = 0; i < count; ++i) {
        const OH_Drawing_String* full = get_name_at(names, i);
        if (!full) continue;
        if (OH_Drawing_FontDescriptor* desc = get_desc(full, all_fonts)) {
          if (desc->fontFamily && desc->fontFamily[0] != '\0') {
            std::string fam(desc->fontFamily);
            out_lower.emplace(ohos::AsciiLower(fam), fam);
          }
          if (desc->fullName && desc->fullName[0] != '\0') {
            std::string fn(desc->fullName);
            std::string canonical = (desc->fontFamily && desc->fontFamily[0] != '\0')
                                        ? std::string(desc->fontFamily)
                                        : fn;
            out_lower.emplace(ohos::AsciiLower(fn), canonical);
          }
          destroy_desc(desc);
        }
      }
      destroy_names(names);
    }
  }
#endif

  if (out_lower.empty() && Main()) {
    ohos::WithEnvironment([&](napi_env env) {
      napi_value font_mod = nullptr;
      napi_value list = nullptr;
      bool is_array = false;
      uint32_t len = 0;
      if (!ohos::js::Module(env, "@ohos.font", font_mod) ||
          !ohos::js::Call(env, font_mod, "getSystemFontList", {}, list) ||
          napi_is_array(env, list, &is_array) != napi_ok || !is_array ||
          napi_get_array_length(env, list, &len) != napi_ok) {
        return;
      }
      for (uint32_t i = 0; i < len; ++i) {
        napi_value item = nullptr;
        if (napi_get_element(env, list, i, &item) == napi_ok && item) {
          std::string name = ohos::js::String(env, item);
          if (!name.empty()) {
            out_lower.emplace(ohos::AsciiLower(name), name);
          }
        }
      }
    });
  }
}

void ResolveOhosFontFamily(const std::string& requested_family,
                           bool& out_is_fallback,
                           std::string& out_resolved_family) {
  const auto kind = ohos::ClassifyFontFamily(requested_family);
  if (kind != ohos::GenericFontFamilyKind::Explicit) {
    out_is_fallback = false;
    out_resolved_family = ohos::DefaultResolvedFamilyName(kind);
    return;
  }

  auto& st = HostMetricsState();
  std::unordered_map<std::string, std::string> families;
  {
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.has_cached_fonts) {
      families = st.installed_families_lower;
    }
  }
  if (families.empty()) {
    PopulateInstalledSystemFonts(families);
    if (!families.empty()) {
      std::lock_guard<std::mutex> lock(st.mutex);
      st.installed_families_lower = families;
      st.has_cached_fonts = true;
    }
  }

  const std::string key = ohos::AsciiLower(requested_family);
  if (!families.empty()) {
    auto it = families.find(key);
    if (it != families.end()) {
      out_is_fallback = false;
      out_resolved_family = it->second;
      return;
    }
    out_is_fallback = true;
    out_resolved_family = ohos::DefaultResolvedFamilyName(ohos::GenericFontFamilyKind::SystemSans);
    return;
  }

  // If system font enumeration is unavailable on an older headless runtime,
  // treat HarmonyOS built-in names as native and unknown names as fallback.
  if (key.rfind("harmonyos", 0) == 0) {
    out_is_fallback = false;
    out_resolved_family = requested_family;
  } else {
    out_is_fallback = true;
    out_resolved_family = ohos::DefaultResolvedFamilyName(ohos::GenericFontFamilyKind::SystemSans);
  }
}

bool MeasureTextRunsWithOhDrawing(const std::vector<TextRun>& runs,
                                  const ohos::TextLayoutRequest& req,
                                  const ohos::UnitScale& host_scale,
                                  ohos::TextLayoutResult& out_result) {
  const auto& api = OhDrawing();
  OH_Drawing_FontCollection* collection = SharedOhDrawingFontCollection();
  if (!api.CoreReady() || !collection) {
    return false;
  }

  const ohos::UnitScale scale = ohos::ResolveEffectiveUnitScale(req.scale_factor, host_scale);

  bool any_text = false;
  size_t visible_clusters = 0;
  for (const auto& run : runs) {
    if (!run.text.empty()) {
      any_text = true;
      visible_clusters += ohos::CountVisibleClusters(run.text);
    }
  }
  if (!any_text) {
    out_result = ohos::TextLayoutResult{};
    out_result.source = ohos::TextMeasureSource::Native;
    out_result.scale_factor = scale.density;
    return true;
  }

  std::unique_ptr<OH_Drawing_TypographyStyle, decltype(api.destroy_typography_style)> typo_style(
      api.create_typography_style(), api.destroy_typography_style);
  if (!typo_style) {
    return false;
  }

  const double base_font_size_vp = ohos::ResolveLogicalFontSizeVp(req.font_size, scale);
  const double base_font_size_px = ohos::VpToPx(base_font_size_vp, scale);
  const TextTruncationMode trunc_mode = NormalizeTextTruncationMode(req.truncation_mode);

  if (api.set_typo_word_break) {
    api.set_typo_word_break(typo_style.get(), WORD_BREAK_TYPE_BREAK_WORD);
  }
  if (api.set_typo_align) {
    int align = TEXT_ALIGN_START;
    if (req.text_alignment == TextAlignment::Center) {
      align = TEXT_ALIGN_CENTER;
    } else if (req.text_alignment == TextAlignment::End) {
      align = TEXT_ALIGN_END;
    }
    api.set_typo_align(typo_style.get(), align);
  }
  if (req.line_limit > 0 && api.set_typo_max_lines) {
    api.set_typo_max_lines(typo_style.get(), req.line_limit);
    if (trunc_mode != TextTruncationMode::None) {
      if (api.set_typo_ellipsis) {
        api.set_typo_ellipsis(typo_style.get(), "\xE2\x80\xA6");
      }
      if (api.set_typo_ellipsis_modal) {
        api.set_typo_ellipsis_modal(typo_style.get(), ToOhDrawingEllipsisModal(trunc_mode));
      }
    }
  }
  if (req.line_height > 0.0 && base_font_size_vp > 0.0) {
    const double height_mult = req.line_height / base_font_size_vp;
    if (api.set_typo_use_line_style) api.set_typo_use_line_style(typo_style.get(), true);
    if (api.set_typo_line_style_font_size) {
      api.set_typo_line_style_font_size(typo_style.get(), base_font_size_px);
    }
    if (api.set_typo_line_style_font_height) {
      api.set_typo_line_style_font_height(typo_style.get(), height_mult);
    }
    if (api.set_typo_line_style_only) api.set_typo_line_style_only(typo_style.get(), true);
    if (api.set_typo_line_style_half_leading) {
      api.set_typo_line_style_half_leading(typo_style.get(), true);
    }
  }

  std::unique_ptr<OH_Drawing_TypographyCreate, decltype(api.destroy_handler)> handler(
      api.create_handler(typo_style.get(), collection), api.destroy_handler);
  if (!handler) {
    return false;
  }

  double single_tracking = req.tracking;
  size_t non_empty_runs = 0;
  for (const auto& run : runs) {
    if (run.text.empty()) continue;
    ++non_empty_runs;

    std::unique_ptr<OH_Drawing_TextStyle, decltype(api.destroy_text_style)> text_style(
        api.create_text_style(), api.destroy_text_style);
    if (!text_style) {
      return false;
    }

    const std::string& run_family = run.font_family.empty() ? req.font_family : run.font_family;
    const double run_font_size_vp =
        ohos::ResolveLogicalFontSizeVp(run.font_size > 0.0 ? run.font_size : req.font_size, scale);
    const double run_font_size_px = ohos::VpToPx(run_font_size_vp, scale);
    const int run_weight = run.font_weight > 0 ? run.font_weight : req.font_weight;
    const bool run_italic = run.italic || req.italic;
    const double run_tracking = run.tracking != 0.0 ? run.tracking : req.tracking;
    if (non_empty_runs == 1) {
      single_tracking = run_tracking;
    }

    api.set_text_font_size(text_style.get(), run_font_size_px);
    api.set_text_font_weight(text_style.get(), ToOhDrawingFontWeight(run_weight));
    api.set_text_font_style(text_style.get(), run_italic ? FONT_STYLE_ITALIC : FONT_STYLE_NORMAL);

    const std::vector<std::string> family_storage = ohos::BuildFontFamilyList(run_family);
    if (!family_storage.empty()) {
      std::vector<const char*> family_ptrs;
      family_ptrs.reserve(family_storage.size());
      for (const auto& fam : family_storage) {
        family_ptrs.push_back(fam.c_str());
      }
      api.set_text_font_families(text_style.get(), static_cast<int>(family_ptrs.size()),
                                 family_ptrs.data());
    }
    if (run_tracking != 0.0 && api.set_text_letter_spacing) {
      api.set_text_letter_spacing(text_style.get(), ohos::VpToPx(run_tracking, scale));
    }
    if (req.line_height > 0.0 && run_font_size_vp > 0.0) {
      const double run_height_mult = req.line_height / run_font_size_vp;
      if (api.set_text_font_height) api.set_text_font_height(text_style.get(), run_height_mult);
      if (api.set_text_half_leading) api.set_text_half_leading(text_style.get(), true);
    }

    api.push_text_style(handler.get(), text_style.get());
    api.add_text(handler.get(), run.text.c_str());
    if (api.pop_text_style) {
      api.pop_text_style(handler.get());
    }
  }

  std::unique_ptr<OH_Drawing_Typography, decltype(api.destroy_typography)> typography(
      api.create_typography(handler.get()), api.destroy_typography);
  if (!typography) {
    return false;
  }

  constexpr double kUnconstrainedWidthPx = 1000000.0;
  const double layout_width_px =
      req.max_width > 0.0 ? ohos::VpToPx(req.max_width, scale) : kUnconstrainedWidthPx;
  api.layout(typography.get(), layout_width_px);

  const int line_count =
      api.get_line_count ? static_cast<int>(api.get_line_count(typography.get())) : 1;
  const double longest_line_px = api.get_longest_line(typography.get());
  const double height_px = api.get_height(typography.get());
  bool truncated = api.did_exceed_max_lines ? api.did_exceed_max_lines(typography.get()) : false;
  if (req.max_width > 0.0 && req.line_limit > 0 && longest_line_px > layout_width_px + 0.5) {
    truncated = true;
  }

  double first_baseline_px = 0.0;
  double last_baseline_px = 0.0;
  if (line_count > 0) {
    OH_Drawing_LineMetrics first_lm{};
    if (api.get_line_metrics_at && api.get_line_metrics_at(typography.get(), 0, &first_lm)) {
      first_baseline_px = first_lm.y + first_lm.ascender;
    } else if (api.get_alphabetic_baseline) {
      first_baseline_px = api.get_alphabetic_baseline(typography.get());
    }
    if (line_count > 1) {
      OH_Drawing_LineMetrics last_lm{};
      if (api.get_line_metrics_at &&
          api.get_line_metrics_at(typography.get(), line_count - 1, &last_lm)) {
        last_baseline_px = last_lm.y + last_lm.ascender;
      } else {
        last_baseline_px = first_baseline_px;
      }
    } else {
      last_baseline_px = first_baseline_px;
    }
  }

  const double raw_width_vp = std::max(0.0, ohos::PxToVp(longest_line_px, scale));
  const double effective_tracking = non_empty_runs == 1 ? single_tracking : req.tracking;
  const double normalized_width_vp = ohos::NormalizeOhDrawingLineWidthVp(
      raw_width_vp, effective_tracking, visible_clusters, /*match_arkui_trailing_advance=*/true);

  out_result.source = ohos::TextMeasureSource::Native;
  out_result.size.width = normalized_width_vp;
  out_result.size.height = std::max(0.0, ohos::PxToVp(height_px, scale));
  out_result.line_count = line_count;
  out_result.first_baseline = std::max(0.0, ohos::PxToVp(first_baseline_px, scale));
  out_result.last_baseline =
      std::max(out_result.first_baseline, ohos::PxToVp(last_baseline_px, scale));
  out_result.is_truncated = truncated;
  out_result.scale_factor = scale.density;

  ohos::ApplyInterLineSpacing(out_result, req.line_spacing);
  return true;
}

bool MeasureTextWithMeasureUtils(const std::string& text,
                                 const ohos::TextLayoutRequest& req,
                                 const ohos::UnitScale& host_scale,
                                 ohos::TextLayoutResult& out_result) {
  if (CurrentUiHostState() != ohos::UiHostState::Active || !Main()) {
    return false;
  }
  auto host = WindowManager::GetInstance().GetCurrent();
  auto state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
  if (!state || !state->alive || state->destroying) {
    return false;
  }
  const ohos::UnitScale scale = ohos::ResolveEffectiveUnitScale(req.scale_factor, host_scale);
  bool ok = false;
  ohos::UseWindow(state, [&] {
    napi_value context = nullptr, measure = nullptr, js_options = nullptr;
    napi_value measured = nullptr, value = nullptr;
    const auto env = state->env;
    if (!ohos::js::Call(env, ohos::WindowObject(state), "getUIContext", {}, context) ||
        !ohos::js::Call(env, context, "getMeasureUtils", {}, measure)) {
      return;
    }
    const double font_size_vp = ohos::ResolveLogicalFontSizeVp(req.font_size, scale);
    napi_create_object(env, &js_options);
    napi_set_named_property(env, js_options, "textContent", ohos::String(env, text));
    // Pass explicit "vp" length strings so ArkUI does not re-apply fp scaling
    // to already-resolved logical point dimensions.
    napi_set_named_property(env, js_options, "fontSize",
                            ohos::String(env, ohos::FormatArkUiLengthVp(font_size_vp)));
    napi_set_named_property(env, js_options, "fontWeight", ohos::Number(env, req.font_weight));
    if (req.italic) {
      napi_set_named_property(env, js_options, "fontStyle", ohos::Number(env, 1));
    }
    const auto families = ohos::BuildFontFamilyList(req.font_family);
    if (!families.empty()) {
      napi_set_named_property(env, js_options, "fontFamily", ohos::String(env, families.front()));
    }
    if (req.max_width > 0.0) {
      napi_set_named_property(env, js_options, "constraintWidth",
                              ohos::String(env, ohos::FormatArkUiLengthVp(req.max_width)));
    }
    if (req.line_limit > 0) {
      napi_set_named_property(env, js_options, "maxLines", ohos::Number(env, req.line_limit));
      napi_set_named_property(
          env, js_options, "overflow",
          ohos::Number(env, NormalizeTextTruncationMode(req.truncation_mode) ==
                                    TextTruncationMode::None
                                ? ARKUI_TEXT_OVERFLOW_CLIP
                                : ARKUI_TEXT_OVERFLOW_ELLIPSIS));
    }
    if (req.tracking != 0.0) {
      napi_set_named_property(env, js_options, "letterSpacing",
                              ohos::String(env, ohos::FormatArkUiLengthVp(req.tracking)));
    }
    if (req.line_height > 0.0) {
      napi_set_named_property(env, js_options, "lineHeight",
                              ohos::String(env, ohos::FormatArkUiLengthVp(req.line_height)));
    }
    if (!ohos::js::Call(env, measure, "measureTextSize", {js_options}, measured)) {
      return;
    }
    double width_px = 0.0;
    double height_px = 0.0;
    if (ohos::js::Property(env, measured, "width", value)) {
      napi_get_value_double(env, value, &width_px);
    }
    if (ohos::js::Property(env, measured, "height", value)) {
      napi_get_value_double(env, value, &height_px);
    }
    out_result = ohos::TextLayoutResult{};
    out_result.source = ohos::TextMeasureSource::Native;
    out_result.size.width = std::max(0.0, ohos::PxToVp(width_px, scale));
    out_result.size.height = std::max(0.0, ohos::PxToVp(height_px, scale));
    out_result.scale_factor = scale.density;
    ok = true;
  });
  return ok;
}

ohos::TextLayoutResult MeasureOhosText(const std::string& text,
                                       const ohos::TextLayoutRequest& req,
                                       bool allow_measure_utils,
                                       bool allow_fallback) {
  const bool input_valid = !ohos::HasEmbeddedNul(text) && !ohos::HasEmbeddedNul(req.font_family);
  const ohos::UiHostState host_state = CurrentUiHostState();
  if (!input_valid) {
    return ohos::TextLayoutResult{};
  }
  const ohos::UnitScale host_scale = QueryOhosUnitScale();
  const ohos::UnitScale eff_scale = ohos::ResolveEffectiveUnitScale(req.scale_factor, host_scale);

  if (text.empty()) {
    const bool oh_drawing_ready =
        OhDrawing().CoreReady() && SharedOhDrawingFontCollection() != nullptr;
    const bool mu_ready = allow_measure_utils && host_state == ohos::UiHostState::Active;
    ohos::TextLayoutResult empty{};
    empty.source = ohos::ClassifyTextMeasureSource(true, oh_drawing_ready, host_state, mu_ready,
                                                   allow_fallback);
    empty.scale_factor = eff_scale.density;
    return empty;
  }

  TextRun single{};
  single.text = text;
  single.font_family = req.font_family;
  single.font_size = req.font_size;
  single.font_weight = req.font_weight;
  single.italic = req.italic;
  single.tracking = req.tracking;

  ohos::TextLayoutResult result{};
  const bool oh_ok = MeasureTextRunsWithOhDrawing({single}, req, host_scale, result);
  if (oh_ok) {
    result.source =
        ohos::ClassifyTextMeasureSource(true, true, host_state, false, allow_fallback);
    return result;
  }

  const bool mu_ok =
      allow_measure_utils && MeasureTextWithMeasureUtils(text, req, host_scale, result);
  result.source =
      ohos::ClassifyTextMeasureSource(true, false, host_state, mu_ok, allow_fallback);
  if (result.source != ohos::TextMeasureSource::Native) {
    result = ohos::TextLayoutResult{};
    result.source =
        ohos::ClassifyTextMeasureSource(true, false, host_state, false, allow_fallback);
    result.scale_factor = eff_scale.density;
  }
  return result;
}

void RefreshAllNodeTypography() {
  if (!Main()) return;
  for (auto& entry : callbacks) {
    auto* impl = entry.second;
    if (!impl || !impl->native || !impl->platform) continue;
    const auto type = impl->platform->type;
    if (type == ARKUI_NODE_TEXT || type == ARKUI_NODE_BUTTON || type == ARKUI_NODE_TEXT_INPUT ||
        type == ARKUI_NODE_TEXT_AREA) {
      impl->ApplyNativeFont();
      impl->InvalidateIntrinsicSize();
    }
  }
}

}  // namespace

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  if (ohos::HasEmbeddedNul(text) || ohos::HasEmbeddedNul(options.font_family) || text.empty()) {
    return Size{0.0, 0.0};
  }
  const ohos::TextLayoutRequest req = ohos::MakeTextLayoutRequest(options);
  const ohos::TextLayoutResult result =
      MeasureOhosText(text, req, /*allow_measure_utils=*/true, /*allow_fallback=*/true);
  if (result.source == ohos::TextMeasureSource::Native) {
    return ohos::ToTextMetrics(result, req.max_width).measured_size;
  }
  return MeasureTextFallback(text, options);
}

TextMetrics View::Impl::MeasureNativeTextMetrics(const std::string& text,
                                                 const TextMeasureOptions& options) {
  if (ohos::HasEmbeddedNul(text) || ohos::HasEmbeddedNul(options.font_family)) {
    TextMetrics invalid{};
    invalid.backend = ViewBackend::Native;
    invalid.ink_source = TextInkMetricsSource::Unavailable;
    return invalid;
  }
  const ohos::TextLayoutRequest req = ohos::MakeTextLayoutRequest(options);
  const ohos::TextLayoutResult result =
      MeasureOhosText(text, req, /*allow_measure_utils=*/true, /*allow_fallback=*/false);
  TextMetrics metrics = ohos::ToTextMetrics(result, req.max_width);
  if (metrics.valid) {
    // Public ArkUI / OH_Drawing path does not expose tight glyph ink extents.
    FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
  }
  return metrics;
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions& options) {
  FontMetrics result{};
  if (ohos::HasEmbeddedNul(options.font_family)) {
    return result;
  }
  const auto& api = OhDrawing();
  OH_Drawing_FontCollection* collection = SharedOhDrawingFontCollection();
  if (!api.CoreReady() || !api.get_line_metrics_at || !collection) {
    return result;
  }

  const ohos::UnitScale scale = QueryOhosUnitScale();
  const double font_size_vp = ohos::ResolveLogicalFontSizeVp(options.font_size, scale);
  const double font_size_px = ohos::VpToPx(font_size_vp, scale);

  bool is_fallback = false;
  std::string resolved_family;
  ResolveOhosFontFamily(options.font_family, is_fallback, resolved_family);

  std::unique_ptr<OH_Drawing_TypographyStyle, decltype(api.destroy_typography_style)> typo_style(
      api.create_typography_style(), api.destroy_typography_style);
  std::unique_ptr<OH_Drawing_TextStyle, decltype(api.destroy_text_style)> text_style(
      api.create_text_style(), api.destroy_text_style);
  if (!typo_style || !text_style) {
    return result;
  }

  api.set_text_font_size(text_style.get(), font_size_px);
  api.set_text_font_weight(text_style.get(), ToOhDrawingFontWeight(options.font_weight));
  api.set_text_font_style(text_style.get(),
                          options.italic ? FONT_STYLE_ITALIC : FONT_STYLE_NORMAL);
  const std::vector<std::string> family_storage =
      ohos::BuildFontFamilyList(options.font_family, is_fallback);
  if (!family_storage.empty()) {
    std::vector<const char*> family_ptrs;
    family_ptrs.reserve(family_storage.size());
    for (const auto& fam : family_storage) {
      family_ptrs.push_back(fam.c_str());
    }
    api.set_text_font_families(text_style.get(), static_cast<int>(family_ptrs.size()),
                               family_ptrs.data());
  }

  std::unique_ptr<OH_Drawing_TypographyCreate, decltype(api.destroy_handler)> handler(
      api.create_handler(typo_style.get(), collection), api.destroy_handler);
  if (!handler) {
    return result;
  }
  api.push_text_style(handler.get(), text_style.get());
  api.add_text(handler.get(), "Hgx");

  std::unique_ptr<OH_Drawing_Typography, decltype(api.destroy_typography)> typography(
      api.create_typography(handler.get()), api.destroy_typography);
  if (!typography) {
    return result;
  }

  api.layout(typography.get(), 1000000.0);
  OH_Drawing_LineMetrics lm{};
  if (!api.get_line_metrics_at(typography.get(), 0, &lm)) {
    return result;
  }
  const OH_Drawing_Font_Metrics& fm = lm.firstCharMetrics;
  const double raw_ascent_px = fm.ascent != 0.0f ? static_cast<double>(fm.ascent) : lm.ascender;
  const double raw_descent_px = fm.descent > 0.0f ? static_cast<double>(fm.descent) : lm.descender;
  const double raw_leading_px = fm.leading > 0.0f ? static_cast<double>(fm.leading) : 0.0;
  const double raw_cap_px = fm.capHeight > 0.0f ? static_cast<double>(fm.capHeight) : lm.capHeight;
  const double raw_x_px = fm.xHeight > 0.0f ? static_cast<double>(fm.xHeight) : lm.xHeight;

  return ohos::BuildFontMetricsFromRawPx(font_size_vp, raw_ascent_px, raw_descent_px,
                                         raw_leading_px, raw_cap_px, raw_x_px, scale, is_fallback,
                                         resolved_family);
}

TextLayoutMetrics View::Impl::MeasureNativeTextLayout(const std::string& text,
                                                      const TextLayoutOptions& options) {
  if (ohos::HasEmbeddedNul(text) || ohos::HasEmbeddedNul(options.font_family)) {
    return TextLayoutMetrics{};
  }
  const ohos::TextLayoutRequest req =
      ohos::MakeTextLayoutRequest(options, TextTruncationMode::Tail);
  const ohos::TextLayoutResult result =
      MeasureOhosText(text, req, /*allow_measure_utils=*/false, /*allow_fallback=*/false);
  return ohos::ToTextLayoutMetrics(result, Rectangle{0.0, 0.0, req.max_width, 0.0},
                                   req.text_alignment, TextVerticalAlignment::Top);
}

TextLayoutMetrics View::Impl::MeasureNativeTextRunsLayout(const std::vector<TextRun>& runs,
                                                          const TextLayoutOptions& options) {
  if (ohos::HasEmbeddedNul(options.font_family)) {
    return TextLayoutMetrics{};
  }
  for (const auto& run : runs) {
    if (ohos::HasEmbeddedNul(run.text) || ohos::HasEmbeddedNul(run.font_family)) {
      return TextLayoutMetrics{};
    }
  }
  const ohos::TextLayoutRequest req =
      ohos::MakeTextLayoutRequest(options, TextTruncationMode::Tail);
  const ohos::UnitScale host_scale = QueryOhosUnitScale();
  ohos::TextLayoutResult result{};
  if (!MeasureTextRunsWithOhDrawing(runs, req, host_scale, result)) {
    return TextLayoutMetrics{};
  }
  return ohos::ToTextLayoutMetrics(result, Rectangle{0.0, 0.0, req.max_width, 0.0},
                                   req.text_alignment, TextVerticalAlignment::Top);
}

TextLayoutMetrics View::Impl::GetNativeLabelTextLayoutMetrics() const {
  if (!Main() || !native || !platform || platform->type != ARKUI_NODE_TEXT) {
    return TextLayoutMetrics{};
  }

  const bool visible_border = border_width > 0.0 && border_color.a != 0;
  const EdgeInsets insets = EdgeInsets::All(visible_border ? border_width : 0.0);
  const Rectangle current_frame = has_frame ? frame : GetNativeFrame();
  const double content_w = std::max(0.0, current_frame.width - insets.left - insets.right);
  const double content_h = std::max(0.0, current_frame.height - insets.top - insets.bottom);

  ohos::TextLayoutRequest req{};
  req.font_family = font_family.value_or("");
  req.font_size = font_size;
  req.font_weight = font_weight > 0 ? font_weight : 400;
  req.italic = false;
  req.max_width = current_frame.width > 0.0 ? content_w : 0.0;
  req.line_limit = line_limit;
  req.line_height = line_height;
  req.line_spacing = line_spacing;
  req.tracking = tracking;
  req.text_alignment = text_alignment;
  req.truncation_mode = NormalizeTextTruncationMode(truncation_mode);

  std::vector<TextRun> runs_input;
  if (!text_runs.empty()) {
    runs_input = text_runs;
  } else {
    const std::string text = NodeTextValue(Node(*this), NODE_TEXT_CONTENT);
    if (!text.empty()) {
      TextRun single{};
      single.text = text;
      single.font_family = req.font_family;
      single.font_size = req.font_size;
      single.font_weight = req.font_weight;
      single.tracking = req.tracking;
      runs_input.push_back(std::move(single));
    }
  }

  auto host = owner ? owner->GetWindow() : nullptr;
  auto state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
  const ohos::UnitScale host_scale = QueryOhosUnitScale(state);

  ohos::TextLayoutResult result{};
  if (!MeasureTextRunsWithOhDrawing(runs_input, req, host_scale, result)) {
    return TextLayoutMetrics{};
  }

  TextLayoutMetrics metrics = ohos::ToTextLayoutMetrics(
      result, Rectangle{0.0, 0.0, content_w, content_h}, text_alignment, text_vertical_alignment);
  if (!metrics.valid) {
    return TextLayoutMetrics{};
  }
  metrics.content_insets = insets;
  metrics.logical_bounds.x += insets.left;
  metrics.logical_bounds.y += insets.top;
  if (metrics.line_count > 0) {
    metrics.first_baseline += insets.top;
    metrics.last_baseline += insets.top;
  }
  return metrics;
}

ControlMeasureResult View::Impl::MeasureNativeControl(const ControlMeasureOptions&,
                                                      const std::vector<std::string>&,
                                                      const std::shared_ptr<Window>&) {
  return ControlMeasureResult{};
}

void View::Impl::ReleaseNativeControlMeasureResources() {}

Size View::Impl::GetNativeIntrinsicSize() const {
  if (!Main() || !native)
    return {};
  if (platform->type == ARKUI_NODE_IMAGE)
    return image ? image->GetSize() : Size{};
  if (platform->type == ARKUI_NODE_STACK)
    return {};

  const std::string content =
      NodeTextValue(Node(*this), platform->type == ARKUI_NODE_BUTTON ? NODE_BUTTON_LABEL
                                 : platform->type == ARKUI_NODE_TEXT
                                     ? NODE_TEXT_CONTENT
                                     : Platform::TextAttribute(multiline));
  ohos::TextLayoutRequest req{};
  req.font_size = font_size;
  req.font_weight = font_weight > 0 ? font_weight : 400;
  if (font_family) {
    req.font_family = *font_family;
  }
  if (platform->type == ARKUI_NODE_TEXT) {
    req.line_limit = line_limit;
    req.line_height = line_height;
    req.line_spacing = line_spacing;
    req.tracking = tracking;
    req.truncation_mode = NormalizeTextTruncationMode(truncation_mode);
  }
  Size result{};
  if (!content.empty()) {
    const ohos::TextLayoutResult measured =
        MeasureOhosText(content, req, /*allow_measure_utils=*/true, /*allow_fallback=*/true);
    if (measured.source == ohos::TextMeasureSource::Native) {
      result = measured.size;
    } else {
      result = MeasureTextFallback(content, ohos::ToTextMeasureOptions(req));
    }
  }
  if (platform->type == ARKUI_NODE_BUTTON) {
    result.width += 32;
    result.height = std::max(40., result.height + 16);
  }
  if (platform->type == ARKUI_NODE_TEXT_INPUT || platform->type == ARKUI_NODE_TEXT_AREA) {
    result.width = std::max(120., result.width + 32);
    result.height = std::max(multiline ? 80. : 40., result.height + 16);
  }
  return result;
}
void View::Impl::AddNativeSubview(Impl& child, size_t index) {
  if (Main() && native && child.native)
    NodeApi()->insertChildAt(Node(*this), Node(child), index);
}
void View::Impl::RemoveNativeSubview(Impl& child) {
  if (Main()) Platform::HideTooltips(child);
  if (Main() && native && child.native)
    NodeApi()->removeChild(Node(*this), Node(child));
}
void View::Impl::SetNativeVisible(bool value) {
  if (Main() && !value) Platform::HideTooltips(*this);
  if (Main() && native && !is_root)
    NodeInt(Node(*this), NODE_VISIBILITY, value ? ARKUI_VISIBILITY_VISIBLE : ARKUI_VISIBILITY_NONE);
}
void View::Impl::SetNativeEnabled(bool value) {
  if (Main() && !value) Platform::HideTooltips(*this);
  if (Main() && native && !is_root)
    NodeInt(Node(*this), NODE_ENABLED, value);
}
bool View::Impl::IsNativeEnabled() const {
  return Int(Node(*this), NODE_ENABLED) != 0;
}
void View::Impl::SetNativeBackgroundColor(Color color) {
  ColorAttribute(Node(*this), NODE_BACKGROUND_COLOR, color);
}
void View::Impl::SetNativeBorder(Color color, double width) {
  if (!Main() || !native)
    return;
  if (width > 0.0 && color.a != 0) {
    NodeFloat(Node(*this), NODE_BORDER_WIDTH, static_cast<float>(width));
    ColorAttribute(Node(*this), NODE_BORDER_COLOR, color);
  } else {
    NodeApi()->resetAttribute(Node(*this), NODE_BORDER_WIDTH);
    NodeApi()->resetAttribute(Node(*this), NODE_BORDER_COLOR);
  }
}
void View::Impl::SetNativeCornerRadius(double radius) {
  if (!Main() || !native)
    return;
  if (radius > 0.0)
    NodeFloat(Node(*this), NODE_BORDER_RADIUS, static_cast<float>(radius));
  else
    NodeApi()->resetAttribute(Node(*this), NODE_BORDER_RADIUS);
}
void View::Impl::SetNativeOpacity(double value) {
  if (Main() && native)
    NodeFloat(Node(*this), NODE_OPACITY, static_cast<float>(value));
}
void View::Impl::SetNativeClipToBounds(bool is_clip_to_bounds) {
  if (Main() && native)
    NodeInt(Node(*this), NODE_CLIP, is_clip_to_bounds ? 1 : 0);
}
void View::Impl::SetNativeHitTestVisible(bool is_hit_test_visible) {
  if (Main() && native)
    NodeInt(Node(*this), NODE_HIT_TEST_BEHAVIOR,
            is_hit_test_visible ? ARKUI_HIT_TEST_MODE_DEFAULT : ARKUI_HIT_TEST_MODE_NONE);
}
void View::Impl::SetNativeInactiveHoverEnabled(bool) {}
void View::Impl::SetNativeShadow(bool, Color, double, double, double) {}
void View::Impl::SetNativeCursor(ViewCursor) {}
void View::Impl::SetNativeTransform(double sx, double sy, double deg) {
  if (!Main() || !native)
    return;
  ArkUI_NumberValue scale_vals[2]{};
  scale_vals[0].f32 = static_cast<float>(sx);
  scale_vals[1].f32 = static_cast<float>(sy);
  ArkUI_AttributeItem scale_item{scale_vals, 2, nullptr, nullptr};
  NodeApi()->setAttribute(Node(*this), NODE_SCALE, &scale_item);
  ArkUI_NumberValue rot_vals[5]{};
  rot_vals[2].f32 = 1.0f;
  rot_vals[3].f32 = static_cast<float>(deg);
  ArkUI_AttributeItem rot_item{rot_vals, 5, nullptr, nullptr};
  NodeApi()->setAttribute(Node(*this), NODE_ROTATE, &rot_item);
}
void View::Impl::SetNativeTooltip(const std::optional<std::string>&) try {
  if (!Main() || !native) return;
  platform->HookTooltip(*this);
  if (platform->tooltip_hovered) platform->ShowTooltip(*this);
  else platform->HideTooltip();
} catch (...) {
  platform->tooltip_hovered = false;
}
void View::Impl::SetNativeAccessibilityLabel(const std::optional<std::string>& label) {
  if (!Main() || !native)
    return;
  if (label && label->find('\0') == label->npos)
    NodeText(Node(*this), NODE_ACCESSIBILITY_TEXT, *label);
  else if (!label)
    NodeApi()->resetAttribute(Node(*this), NODE_ACCESSIBILITY_TEXT);
}
void View::Impl::NativeFocus() {
  if (Main() && native && !is_root)
    NodeInt(Node(*this), NODE_FOCUS_STATUS, 1);
}
void View::Impl::NativeBlur() {
  if (Main() && native && !is_root)
    NodeInt(Node(*this), NODE_FOCUS_STATUS, 0);
}
bool View::Impl::IsNativeFocused() const {
  return Int(Node(*this), NODE_FOCUS_STATUS) != 0;
}
ViewInteractionState View::Impl::GetNativeInteractionState() const {
  ViewInteractionState state{};
  if (!Main() || !native) {
    return state;
  }
  const auto type = platform->type;
  const bool focusable = type == ARKUI_NODE_BUTTON || type == ARKUI_NODE_TEXT_INPUT ||
                         type == ARKUI_NODE_TEXT_AREA;
  const bool enabled = IsNativeEnabled();
  state.disabled = enabled ? ViewStateValue::Inactive : ViewStateValue::Active;
  auto win = owner ? owner->GetWindow() : nullptr;
  state.window_focused =
      (win && win->IsFocused()) ? ViewStateValue::Active : ViewStateValue::Inactive;
  state.focused = focusable ? ((enabled && IsNativeFocused()) ? ViewStateValue::Active
                                                              : ViewStateValue::Inactive)
                            : ViewStateValue::NotApplicable;
  state.hovered = (enabled && visible && hit_test_visible && platform->tooltip_hovered)
                      ? ViewStateValue::Active
                      : ViewStateValue::Inactive;
  state.pressed =
      (type == ARKUI_NODE_BUTTON) ? ViewStateValue::Unsupported : ViewStateValue::NotApplicable;
  state.checked = ViewStateValue::NotApplicable;
  state.selected = ViewStateValue::NotApplicable;
  return state;
}
void View::Impl::ResetNativeTransientInteractionState() {
  if (platform) {
    platform->tooltip_hovered = false;
  }
}
void View::Impl::SyncNativeWindowObservation() {}
void View::Impl::StartNativeListening() {
  platform->listening = true;
  if (Main() && native) {
    platform->HookTooltip(*this);
  }
}
void View::Impl::StopNativeListening() {
  platform->listening = false;
}
void View::Impl::ObserveNativeResize(bool observe) {
  platform->resize = observe;
  if (!Main() || !native)
    return;
  if (observe) {
    platform->Hook(*this);
    NodeApi()->registerNodeEvent(Node(*this), NODE_ON_SIZE_CHANGE, 6,
                                 reinterpret_cast<void*>(platform->token));
  } else
    NodeApi()->unregisterNodeEvent(Node(*this), NODE_ON_SIZE_CHANGE);
}
bool View::IsSupported() {
  return Main() && NodeApi();
}
bool View::IsBackendSupported(ViewBackend backend) {
  return backend == ViewBackend::Native && IsSupported();
}
bool View::SetDefaultBackend(ViewBackend backend) {
  return IsBackendSupported(backend);
}
ViewBackend View::GetDefaultBackend() {
  return ViewBackend::Native;
}

uint64_t View::Impl::GetNativeFeatureContextToken(ViewBackend backend) {
  if (backend != ViewBackend::Native) {
    return 0;
  }
  uint64_t token = ohos::EnvironmentGeneration() << 3;
  if (Main()) token |= 4ULL;
  if (NodeApi() != nullptr) token |= 2ULL;
  if (IsMainThreadDispatchSupported()) token |= 1ULL;
  return token;
}

ViewFeatureSupport View::Impl::QueryNativeBackendFeatureSupport(ViewBackend backend,
                                                                ViewFeature feature) {
  if (backend != ViewBackend::Native) {
    return ViewFeatureSupport::Unavailable;
  }
  if (feature == ViewFeature::PartialCapture) {
    return ViewFeatureSupport::Unavailable;
  }
  const bool host_ready = Main() && NodeApi() != nullptr;
  if (feature == ViewFeature::FrameNotification) {
    return (host_ready && IsMainThreadDispatchSupported()) ? ViewFeatureSupport::Approximate
                                                           : ViewFeatureSupport::Unavailable;
  }
  if (!host_ready) {
    return ViewFeatureSupport::Unknown;
  }
  switch (feature) {
    case ViewFeature::FixedLineHeight:
      return ViewFeatureSupport::Native;
    case ViewFeature::TextTruncation:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::FontWeightResolution:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::RoundedCornerClipping:
      return ViewFeatureSupport::Native;
    case ViewFeature::Antialiasing:
      return ViewFeatureSupport::Native;
    case ViewFeature::PartialCapture:
      return ViewFeatureSupport::Unavailable;
    case ViewFeature::FrameNotification:
      return IsMainThreadDispatchSupported() ? ViewFeatureSupport::Approximate
                                             : ViewFeatureSupport::Unavailable;
  }
  return ViewFeatureSupport::Unknown;
}

ViewFeatureSupport View::Impl::QueryNativeFeatureSupport(ViewFeature feature) const {
  if (feature == ViewFeature::PartialCapture) {
    return ViewFeatureSupport::Unavailable;
  }
  const bool host_ready = Main() && NodeApi() != nullptr;
  if (feature == ViewFeature::FrameNotification) {
    return (host_ready && native != nullptr && IsMainThreadDispatchSupported())
               ? ViewFeatureSupport::Approximate
               : ViewFeatureSupport::Unavailable;
  }
  if (editor != nullptr) {
    // TextView has no native ArkUI control implementation on OpenHarmony.
    return ViewFeatureSupport::Unavailable;
  }
  if (!host_ready || !native) {
    return ViewFeatureSupport::Unknown;
  }
  if (feature == ViewFeature::Antialiasing && is_canvas) {
    // CanvasView records drawing state on an ArkUI container without native drawing.
    return ViewFeatureSupport::StoredOnly;
  }
  return View::GetBackendFeatureSupport(backend, feature);
}
std::shared_ptr<View> Window::GetContentView() const {
  auto state = ohos::FindWindowState(GetNativeObject());
  return Main() && state && state->alive ? state->content_view : nullptr;
}
namespace ohos {
void NotifyViewMetricsContextChanged() {
  EnsureTextHostHooks();
  detail::InvalidateViewTextMetricsCache();
}
void DetachViewContent(const std::shared_ptr<WindowState>& state) {
  NotifyViewMetricsContextChanged();
  if (!state || !state->content_view)
    return;
  auto& impl = ViewInternal::Of(*state->content_view);
  impl.platform->Unmount(impl);
}
bool AttachViewContent(napi_env env, napi_value window, napi_value content, napi_value tooltip_host) {
  if (!Main())
    return false;
  auto wrapped = AttachWindow(env, window);
  auto state = wrapped ? FindWindowState(wrapped->GetNativeObject()) : nullptr;
  ArkUI_NodeContentHandle handle = nullptr;
  if (!state || state->env != env)
    return false;
  const int32_t content_status = OH_ArkUI_GetNodeContentFromNapiValue(env, content, &handle);
  if (content_status != 0 || !handle) {
    NATIVEAPI_LOG_ERROR("View",
                        "OH_ArkUI_GetNodeContentFromNapiValue failed, status=" << content_status);
    return false;
  }
  auto root = state->content_view;
  if (!root)
    root = std::make_shared<View>();
  auto& impl = ViewInternal::Of(*root);
  if (!impl.native)
    return false;
  if (impl.platform->content == handle) {
    if (!tooltip_host) return true;
    napi_value previous = nullptr;
    bool same = false;
    if (impl.platform->tooltip_host &&
        napi_get_reference_value(env, impl.platform->tooltip_host, &previous) == napi_ok &&
        napi_strict_equals(env, previous, tooltip_host, &same) == napi_ok && same) return true;
    napi_ref replacement = nullptr;
    if (napi_create_reference(env, tooltip_host, 1, &replacement) != napi_ok) return false;
    Impl::Platform::HideTooltips(impl);
    impl.platform->DisposeTooltipHost();
    impl.platform->tooltip_host = replacement;
    return true;
  }
  napi_ref reference = nullptr, tooltip_reference = nullptr;
  if (napi_create_reference(env, content, 1, &reference) != napi_ok)
    return false;
  if (tooltip_host && napi_create_reference(env, tooltip_host, 1, &tooltip_reference) != napi_ok) {
    napi_delete_reference(env, reference);
    return false;
  }
  impl.platform->Unmount(impl);
  const int32_t add_status = OH_ArkUI_NodeContent_AddNode(handle, Node(impl));
  if (add_status != 0) {
    NATIVEAPI_LOG_ERROR("View", "OH_ArkUI_NodeContent_AddNode failed, status=" << add_status);
    napi_delete_reference(env, reference);
    if (tooltip_reference) napi_delete_reference(env, tooltip_reference);
    return false;
  }
  impl.platform->tooltip_host = tooltip_reference;
  impl.platform->content = handle;
  impl.platform->content_ref = reference;
  NodeFloat(Node(impl), NODE_WIDTH_PERCENT, 1);
  NodeFloat(Node(impl), NODE_HEIGHT_PERCENT, 1);
  Impl::InitializeRoot(root, wrapped);
  state->content_view = root;
  NotifyViewMetricsContextChanged();
  return true;
}
}  // namespace ohos
namespace {
int32_t ToArkUiFontWeight(int weight) {
  if (weight <= 150) return ARKUI_FONT_WEIGHT_W100;
  if (weight <= 250) return ARKUI_FONT_WEIGHT_W200;
  if (weight <= 350) return ARKUI_FONT_WEIGHT_W300;
  if (weight <= 450) return ARKUI_FONT_WEIGHT_W400;
  if (weight <= 550) return ARKUI_FONT_WEIGHT_W500;
  if (weight <= 650) return ARKUI_FONT_WEIGHT_W600;
  if (weight <= 750) return ARKUI_FONT_WEIGHT_W700;
  if (weight <= 850) return ARKUI_FONT_WEIGHT_W800;
  return ARKUI_FONT_WEIGHT_W900;
}
}  // namespace
void View::Impl::ApplyNativeTextColor() {
  ColorAttribute(Node(*this), NODE_FONT_COLOR, text_color);
}
void View::Impl::ApplyNativeFont() {
  if (!Main() || !native) return;
  auto host = owner->GetWindow();
  auto state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
  const ohos::UnitScale scale = QueryOhosUnitScale(state);
  auto node = Node(*this);
  if (platform->type == ARKUI_NODE_TEXT) {
    NodeInt(node, NODE_TEXT_WORD_BREAK, ARKUI_WORD_BREAK_BREAK_WORD);
  }
  // ArkUI Text uses fp and has no per-node min/max font scale attributes.
  // Convert logical vp once to compensate for the host's current font scale.
  if (font_size > 0.0) {
    NodeFloat(node, NODE_FONT_SIZE, static_cast<float>(ohos::VpToFp(font_size, scale)));
  } else {
    NodeApi()->resetAttribute(node, NODE_FONT_SIZE);
  }
  if (font_family && !font_family->empty()) {
    const auto families = ohos::BuildFontFamilyList(*font_family);
    if (!families.empty()) {
      NodeText(node, NODE_FONT_FAMILY, families.front());
    } else {
      NodeApi()->resetAttribute(node, NODE_FONT_FAMILY);
    }
  } else {
    NodeApi()->resetAttribute(node, NODE_FONT_FAMILY);
  }
  if (font_weight > 0) NodeInt(node, NODE_FONT_WEIGHT, ToArkUiFontWeight(font_weight));
  else NodeApi()->resetAttribute(node, NODE_FONT_WEIGHT);
  if (platform->type == ARKUI_NODE_TEXT) {
    ApplyNativeLabelTypography(line_spacing);
  }
}
void View::Impl::ApplyNativeTextAlignment() {
  if (Main() && native) NodeInt(Node(*this), NODE_TEXT_ALIGN, static_cast<int>(text_alignment));
}
void View::Impl::ApplyNativeTextVerticalAlignment() {
  if (!Main() || !native || platform->type != ARKUI_NODE_TEXT) return;
  // ArkUI centers the paragraph by default. Keep the native content offset
  // consistent with GetNativeLabelTextLayoutMetrics, including the initial Top.
  const auto alignment = text_vertical_alignment == TextVerticalAlignment::Bottom
                             ? ARKUI_ALIGNMENT_BOTTOM
                         : text_vertical_alignment == TextVerticalAlignment::Center
                             ? ARKUI_ALIGNMENT_CENTER
                             : ARKUI_ALIGNMENT_TOP;
  NodeInt(Node(*this), NODE_ALIGNMENT, alignment);
}
void View::Impl::ApplyNativeLabelTypography(double) {
  if (!Main() || !native || platform->type != ARKUI_NODE_TEXT) return;
  auto node = Node(*this);
  auto host = owner->GetWindow();
  auto state = host ? ohos::FindWindowState(host->GetNativeObject()) : nullptr;
  const ohos::UnitScale scale = QueryOhosUnitScale(state);

  NodeInt(node, NODE_TEXT_WORD_BREAK, ARKUI_WORD_BREAK_BREAK_WORD);
  const TextTruncationMode mode = NormalizeTextTruncationMode(truncation_mode);
  if (line_limit > 0) {
    NodeInt(node, NODE_TEXT_MAX_LINES, line_limit);
    switch (mode) {
      case TextTruncationMode::None:
        NodeInt(node, NODE_TEXT_OVERFLOW, ARKUI_TEXT_OVERFLOW_CLIP);
        NodeApi()->resetAttribute(node, NODE_TEXT_ELLIPSIS_MODE);
        break;
      case TextTruncationMode::Head:
        NodeInt(node, NODE_TEXT_OVERFLOW, ARKUI_TEXT_OVERFLOW_ELLIPSIS);
        NodeInt(node, NODE_TEXT_ELLIPSIS_MODE, ARKUI_ELLIPSIS_MODE_START);
        break;
      case TextTruncationMode::Middle:
        NodeInt(node, NODE_TEXT_OVERFLOW, ARKUI_TEXT_OVERFLOW_ELLIPSIS);
        NodeInt(node, NODE_TEXT_ELLIPSIS_MODE, ARKUI_ELLIPSIS_MODE_CENTER);
        break;
      case TextTruncationMode::Tail:
      default:
        NodeInt(node, NODE_TEXT_OVERFLOW, ARKUI_TEXT_OVERFLOW_ELLIPSIS);
        NodeInt(node, NODE_TEXT_ELLIPSIS_MODE, ARKUI_ELLIPSIS_MODE_END);
        break;
    }
  } else {
    NodeApi()->resetAttribute(node, NODE_TEXT_MAX_LINES);
    NodeApi()->resetAttribute(node, NODE_TEXT_OVERFLOW);
    NodeApi()->resetAttribute(node, NODE_TEXT_ELLIPSIS_MODE);
  }

  if (tracking != 0.0) {
    const double tracking_fp = ohos::VpToFp(tracking, scale);
    NodeFloat(node, NODE_TEXT_LETTER_SPACING, static_cast<float>(tracking_fp));
  } else {
    NodeApi()->resetAttribute(node, NODE_TEXT_LETTER_SPACING);
  }

  double natural_line_height = 0.0;
  if (line_height <= 0.0 && line_spacing < 0.0) {
    FontMetricsOptions fm_opts{};
    fm_opts.font_size = font_size;
    fm_opts.font_weight = font_weight > 0 ? font_weight : 400;
    if (font_family) fm_opts.font_family = *font_family;
    const FontMetrics fm = MeasureNativeFontMetrics(fm_opts);
    if (fm.valid && fm.line_height > 0.0) {
      natural_line_height = fm.line_height;
    }
  }
  const double effective_line_height =
      ohos::ResolveNegativeSpacingLineHeightVp(line_height, line_spacing, natural_line_height);
  if (effective_line_height > 0.0) {
    const double lh_fp = ohos::VpToFp(effective_line_height, scale);
    NodeFloat(node, NODE_TEXT_LINE_HEIGHT, static_cast<float>(lh_fp));
    NodeInt(node, NODE_TEXT_HALF_LEADING, 1);
  } else {
    NodeApi()->resetAttribute(node, NODE_TEXT_LINE_HEIGHT);
    NodeApi()->resetAttribute(node, NODE_TEXT_HALF_LEADING);
  }

  if (line_spacing > 0.0) {
    ArkUI_NumberValue vals[2]{};
    vals[0].f32 = static_cast<float>(line_spacing);
    vals[1].i32 = 1;  // onlyBetweenLines (API 20+; falls back to 1-value form below).
    ArkUI_AttributeItem item2{vals, 2, nullptr, nullptr};
    if (NodeApi()->setAttribute(node, NODE_TEXT_LINE_SPACING, &item2) != 0) {
      NodeFloat(node, NODE_TEXT_LINE_SPACING, static_cast<float>(line_spacing));
    }
  } else {
    NodeApi()->resetAttribute(node, NODE_TEXT_LINE_SPACING);
  }
}
Label::Label(const std::string& text) : View(NativeControl{Create(ARKUI_NODE_TEXT)}) {
  Control(*pimpl_, ARKUI_NODE_TEXT);
  if (Main() && pimpl_->native) {
    pimpl_->ApplyNativeTextVerticalAlignment();
    NodeInt(Node(*pimpl_), NODE_TEXT_WORD_BREAK, ARKUI_WORD_BREAK_BREAK_WORD);
  }
  SetText(text);
}
void Label::SetText(const std::string& text) {
  pimpl_->text_runs.clear();
  if (Main() && text.find('\0') == text.npos && NodeText(Node(*pimpl_), NODE_TEXT_CONTENT, text))
    pimpl_->InvalidateIntrinsicSize();
}
std::string Label::GetText() const {
  return Main() ? NodeTextValue(Node(*pimpl_), NODE_TEXT_CONTENT) : "";
}
void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  std::string combined;
  for (const auto& run : runs) {
    if (ohos::HasEmbeddedNul(run.text) || ohos::HasEmbeddedNul(run.font_family)) {
      return;
    }
    combined += run.text;
  }
  pimpl_->text_runs = runs;
  if (Main() && NodeText(Node(*pimpl_), NODE_TEXT_CONTENT, combined))
    pimpl_->InvalidateIntrinsicSize();
}
void Label::ClearTextRuns() {
  pimpl_->text_runs.clear();
}
Button::Button(const std::string& text) : View(NativeControl{Create(ARKUI_NODE_BUTTON)}) {
  Control(*pimpl_, ARKUI_NODE_BUTTON);
  SetText(text);
}
void Button::SetText(const std::string& text) {
  if (Main() && text.find('\0') == text.npos && NodeText(Node(*pimpl_), NODE_BUTTON_LABEL, text))
    pimpl_->InvalidateIntrinsicSize();
}
std::string Button::GetText() const {
  return Main() ? NodeTextValue(Node(*pimpl_), NODE_BUTTON_LABEL) : "";
}
TextView::TextView(const std::string&) : View(NativeControl{nullptr}) {
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
}

TextField::TextField(const std::string& text) : View(NativeControl{Create(ARKUI_NODE_TEXT_INPUT)}) {
  Control(*pimpl_, ARKUI_NODE_TEXT_INPUT);
  pimpl_->platform->HookText(*pimpl_);
  SetText(text);
}
void TextField::SetText(const std::string& text) {
  if (!Main() || !pimpl_->native || text.find('\0') != text.npos) return;
  auto& p = *pimpl_->platform;
  auto previous = p.last_text;
  p.last_text = text;
  if (!NodeText(Node(*pimpl_), Impl::Platform::TextAttribute(pimpl_->multiline), text))
    p.last_text = previous;
  pimpl_->InvalidateIntrinsicSize();
}
std::string TextField::GetText() const {
  return Main() ? NodeTextValue(Node(*pimpl_), Impl::Platform::TextAttribute(pimpl_->multiline))
                : "";
}
void TextField::SetPlaceholder(const std::optional<std::string>& text) {
  if (!Main() || !pimpl_->native || (text && text->find('\0') != text->npos)) return;
  if (NodeText(Node(*pimpl_), Impl::Platform::PlaceholderAttribute(pimpl_->multiline),
               text.value_or("")))
    pimpl_->placeholder = text;
}
void TextField::SetEditable(bool value) {
  if (Main()) pimpl_->editable = value;
}
void TextField::SetSecure(bool value) {
  if (!Main() || !pimpl_->native || pimpl_->multiline) return;
  if (NodeInt(Node(*pimpl_), NODE_TEXT_INPUT_TYPE,
              value ? ARKUI_TEXTINPUT_TYPE_PASSWORD : ARKUI_TEXTINPUT_TYPE_NORMAL)) {
    pimpl_->secure = value;
    NodeInt(Node(*pimpl_), NODE_TEXT_INPUT_SHOW_PASSWORD_ICON, 0);
  }
}
void TextField::SetMultiline(bool value) {
  auto& p = *pimpl_->platform;
  if (!Main() || !pimpl_->native || value == pimpl_->multiline || (value && pimpl_->secure))
    return;
  auto replacement = Create(value ? ARKUI_NODE_TEXT_AREA : ARKUI_NODE_TEXT_INPUT);
  if (!replacement) return;
  const auto text = GetText();
  const auto bounds = GetFrame();
  const bool enabled = IsEnabled();
  p.HideTooltip(true);
  auto old = Node(*pimpl_);
  auto parent = GetParent();
  NodeApi()->removeNodeEventReceiver(old, Impl::Platform::Event);
  if (parent)
    NodeApi()->removeChild(static_cast<ArkUI_NodeHandle>(parent->GetNativeObject()), old);
  pimpl_->NativeReplaced(replacement);
  pimpl_->multiline = value;
  Control(*pimpl_, value ? ARKUI_NODE_TEXT_AREA : ARKUI_NODE_TEXT_INPUT);
  p.HookText(*pimpl_);
  NodeText(replacement, NODE_ID, "nativeapi-view-" + std::to_string(GetId()));
  if (parent) {
    auto siblings = parent->GetSubviews();
    auto it = std::find_if(siblings.begin(), siblings.end(),
                           [this](const auto& v) { return v.get() == this; });
    NodeApi()->insertChildAt(static_cast<ArkUI_NodeHandle>(parent->GetNativeObject()), replacement,
                             std::distance(siblings.begin(), it));
  }
  SetText(text);
  SetPlaceholder(pimpl_->placeholder);
  pimpl_->ApplyNativeTextColor();
  pimpl_->ApplyNativeFont();
  pimpl_->ApplyNativeTextAlignment();
  SetBordered(pimpl_->bordered);
  if (pimpl_->accessibility_label)
    pimpl_->SetNativeAccessibilityLabel(pimpl_->accessibility_label);
  if (p.resize) pimpl_->ObserveNativeResize(true);
  pimpl_->SetNativeFrame(bounds);
  SetEnabled(enabled);
  pimpl_->SetNativeVisible(IsVisible());
  SetBackgroundColor(GetBackgroundColor());
  NodeApi()->disposeNode(old);
  pimpl_->InvalidateIntrinsicSize();
}
void TextField::SetBordered(bool value) {
  pimpl_->bordered = value;
  if (!Main() || !pimpl_->native) return;
  if (value) {
    NodeApi()->resetAttribute(Node(*pimpl_), NODE_BORDER_WIDTH);
    NodeApi()->resetAttribute(Node(*pimpl_), NODE_PADDING);
  } else {
    NodeFloat(Node(*pimpl_), NODE_BORDER_WIDTH, 0);
    NodeFloat(Node(*pimpl_), NODE_PADDING, 0);
  }
  pimpl_->InvalidateIntrinsicSize();
}
void TextField::SetSelection(TextRange) {}
TextRange TextField::GetSelection() const { return TextRange{0, 0}; }
bool TextField::IsComposing() const { return false; }
ImageView::ImageView() : View(NativeControl{Create(ARKUI_NODE_IMAGE)}) {
  Control(*pimpl_, ARKUI_NODE_IMAGE);
  if (pimpl_->native) NodeInt(Node(*pimpl_), NODE_IMAGE_OBJECT_FIT, ARKUI_OBJECT_FIT_CONTAIN);
}
void ImageView::SetImage(std::shared_ptr<Image> image) {
  if (!Main() || !pimpl_->native) return;
  auto& p = *pimpl_->platform;
  auto* descriptor = image ? OH_ArkUI_DrawableDescriptor_CreateFromPixelMap(
                                 static_cast<OH_PixelmapNativeHandle>(image->GetNativeObject()))
                           : nullptr;
  if (image && !descriptor) {
    NATIVEAPI_LOG_ERROR("ImageView", "OH_ArkUI_DrawableDescriptor_CreateFromPixelMap failed");
    return;
  }
  int code = 0;
  if (descriptor) {
    ArkUI_AttributeItem item{nullptr, 0, nullptr, descriptor};
    code = NodeApi()->setAttribute(Node(*pimpl_), NODE_IMAGE_SRC, &item);
  } else {
    code = NodeApi()->resetAttribute(Node(*pimpl_), NODE_IMAGE_SRC);
  }
  if (code) {
    NATIVEAPI_LOG_WARN("ImageView", "Failed to update NODE_IMAGE_SRC, status=" << code);
    if (descriptor) OH_ArkUI_DrawableDescriptor_Dispose(descriptor);
    return;
  }
  if (p.drawable) OH_ArkUI_DrawableDescriptor_Dispose(p.drawable);
  p.drawable = descriptor;
  pimpl_->image = std::move(image);
  pimpl_->InvalidateIntrinsicSize();
}
}  // namespace nativeapi
