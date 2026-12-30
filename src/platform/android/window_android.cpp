#include <android/native_window.h>
#include <jni.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#include "../../foundation/log.h"
#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_mobile_helpers.h"
#include "../../window_registry.h"
#include "android_runtime.h"
#include "window_close_android.h"

namespace nativeapi::android {
void EmitWindowEvent(const WindowEvent& event);
std::shared_ptr<Window> GetOrCreateActivityWindow();
}  // namespace nativeapi::android

namespace {

using nativeapi::Brightness;
using nativeapi::EdgeInsets;
using nativeapi::IdAllocator;
using nativeapi::Window;
using nativeapi::WindowId;
using nativeapi::WindowOrientation;
using nativeapi::WindowSafeAreaInsetsChangedEvent;
using nativeapi::android::AcquireCurrentActivity;
using nativeapi::android::AddActivityLifecycleHandler;
using nativeapi::android::AddConfigurationChangedHandler;
using nativeapi::android::AddWindowInsetsHandler;
using nativeapi::android::ClearException;
using nativeapi::android::Environment;
using nativeapi::android::IsInitialized;
using nativeapi::android::RunSync;
using nativeapi::android::ToJavaString;
using nativeapi::detail::AndroidScreenOrientationToWindowOrientation;
using nativeapi::detail::EdgeInsetsAlmostEqual;
using nativeapi::detail::IsValidBrightness;
using nativeapi::detail::KeepScreenOnRegistry;
using nativeapi::detail::MergeMaxEdgeInsets;
using nativeapi::detail::NormalizeScreenLuminance;
using nativeapi::detail::ScaleEdgeInsets;
using nativeapi::detail::WindowOrientationToAndroidScreenOrientation;

constexpr jint kFlagKeepScreenOn = 0x00000080;
constexpr jint kFlagDrawsSystemBarBackgrounds = static_cast<jint>(0x80000000);
constexpr jint kSystemUiFlagLayoutStable = 0x00000100;
constexpr jint kSystemUiFlagLayoutHideNavigation = 0x00000200;
constexpr jint kSystemUiFlagLayoutFullscreen = 0x00000400;
constexpr jint kSystemUiFlagLightStatusBar = 0x00002000;
constexpr jint kSystemUiFlagLightNavigationBar = 0x00000010;
constexpr jint kAppearanceLightStatusBars = 8;
constexpr jint kAppearanceLightNavigationBars = 16;
constexpr jint kInsetsTypeSystemBars = 1 | 2 | 4;  // statusBars | navigationBars | captionBar
constexpr jint kInsetsTypeIme = 8;
constexpr jint kInsetsTypeDisplayCutout = 128;

struct AndroidWindowPolicyState {
  std::mutex mutex;
  WindowId activity_window_id = IdAllocator::kInvalidId;
  EdgeInsets safe_area_insets{0.0, 0.0, 0.0, 0.0};
  EdgeInsets keyboard_insets{0.0, 0.0, 0.0, 0.0};
  bool edge_to_edge = false;
  Brightness system_bar_content_brightness = Brightness::System;
  bool keep_screen_on = false;
  WindowOrientation preferred_orientation = WindowOrientation::Unspecified;
  double screen_luminance = -1.0;
  bool handlers_installed = false;
};

AndroidWindowPolicyState& PolicyState() {
  static auto* state = new AndroidWindowPolicyState;
  return *state;
}

jint GetAndroidSdkInt(JNIEnv* env) {
  if (!env) return 0;
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (ClearException(env) || !cls) return 0;
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  if (ClearException(env) || !field) {
    env->DeleteLocalRef(cls);
    return 0;
  }
  const jint sdk = env->GetStaticIntField(cls, field);
  ClearException(env);
  env->DeleteLocalRef(cls);
  return sdk;
}

double ReadDisplayDensity(JNIEnv* env, jobject activity) {
  if (!env || !activity) return 1.0;
  jclass activity_cls = env->GetObjectClass(activity);
  if (ClearException(env) || !activity_cls) return 1.0;
  jmethodID get_res = env->GetMethodID(activity_cls, "getResources", "()Landroid/content/res/Resources;");
  if (ClearException(env) || !get_res) return 1.0;
  jobject resources = env->CallObjectMethod(activity, get_res);
  if (ClearException(env) || !resources) return 1.0;

  jclass res_cls = env->GetObjectClass(resources);
  jmethodID get_metrics =
      res_cls ? env->GetMethodID(res_cls, "getDisplayMetrics", "()Landroid/util/DisplayMetrics;")
              : nullptr;
  if (ClearException(env) || !get_metrics) return 1.0;
  jobject metrics = env->CallObjectMethod(resources, get_metrics);
  if (ClearException(env) || !metrics) return 1.0;

  jclass metrics_cls = env->GetObjectClass(metrics);
  jfieldID density_field = metrics_cls ? env->GetFieldID(metrics_cls, "density", "F") : nullptr;
  if (ClearException(env) || !density_field) return 1.0;
  const jfloat density = env->GetFloatField(metrics, density_field);
  ClearException(env);
  return (std::isfinite(density) && density > 0.0f) ? static_cast<double>(density) : 1.0;
}

bool IsSystemNightMode(JNIEnv* env, jobject activity) {
  if (!env || !activity) return false;
  jclass activity_cls = env->GetObjectClass(activity);
  if (ClearException(env) || !activity_cls) return false;
  jmethodID get_res =
      env->GetMethodID(activity_cls, "getResources", "()Landroid/content/res/Resources;");
  if (ClearException(env) || !get_res) return false;
  jobject resources = env->CallObjectMethod(activity, get_res);
  if (ClearException(env) || !resources) return false;

  jclass res_cls = env->GetObjectClass(resources);
  jmethodID get_config =
      res_cls ? env->GetMethodID(res_cls, "getConfiguration", "()Landroid/content/res/Configuration;")
              : nullptr;
  if (ClearException(env) || !get_config) return false;
  jobject config = env->CallObjectMethod(resources, get_config);
  if (ClearException(env) || !config) return false;

  jclass config_cls = env->GetObjectClass(config);
  jfieldID ui_mode_field = config_cls ? env->GetFieldID(config_cls, "uiMode", "I") : nullptr;
  if (ClearException(env) || !ui_mode_field) return false;
  const jint ui_mode = env->GetIntField(config, ui_mode_field);
  ClearException(env);
  constexpr jint kUiModeNightMask = 0x30;
  constexpr jint kUiModeNightYes = 0x20;
  return (ui_mode & kUiModeNightMask) == kUiModeNightYes;
}

jobject GetActivityWindow(JNIEnv* env, jobject activity) {
  if (!env || !activity) return nullptr;
  jclass cls = env->GetObjectClass(activity);
  if (ClearException(env) || !cls) return nullptr;
  jmethodID get_window = env->GetMethodID(cls, "getWindow", "()Landroid/view/Window;");
  if (ClearException(env) || !get_window) return nullptr;
  jobject win = env->CallObjectMethod(activity, get_window);
  if (ClearException(env)) return nullptr;
  return win;
}

jobject GetDecorView(JNIEnv* env, jobject window) {
  if (!env || !window) return nullptr;
  jclass cls = env->GetObjectClass(window);
  if (ClearException(env) || !cls) return nullptr;
  jmethodID get_decor = env->GetMethodID(cls, "getDecorView", "()Landroid/view/View;");
  if (ClearException(env) || !get_decor) return nullptr;
  jobject decor = env->CallObjectMethod(window, get_decor);
  if (ClearException(env)) return nullptr;
  return decor;
}

bool ReadAndroidGraphicsInsets(JNIEnv* env, jobject insets_obj, double density, EdgeInsets& out) {
  if (!env || !insets_obj) return false;
  jclass cls = env->GetObjectClass(insets_obj);
  if (ClearException(env) || !cls) return false;
  jfieldID top_f = env->GetFieldID(cls, "top", "I");
  jfieldID right_f = env->GetFieldID(cls, "right", "I");
  jfieldID bottom_f = env->GetFieldID(cls, "bottom", "I");
  jfieldID left_f = env->GetFieldID(cls, "left", "I");
  if (ClearException(env) || !top_f || !right_f || !bottom_f || !left_f) return false;

  const jint top = env->GetIntField(insets_obj, top_f);
  const jint right = env->GetIntField(insets_obj, right_f);
  const jint bottom = env->GetIntField(insets_obj, bottom_f);
  const jint left = env->GetIntField(insets_obj, left_f);
  if (ClearException(env)) return false;
  out = ScaleEdgeInsets(top, right, bottom, left, density);
  return true;
}

bool QueryLiveWindowInsets(JNIEnv* env,
                           jobject activity,
                           EdgeInsets& out_safe,
                           EdgeInsets& out_keyboard) {
  if (!env || !activity) return false;
  const jint sdk = GetAndroidSdkInt(env);
  if (sdk < 23) return false;

  jobject win = GetActivityWindow(env, activity);
  jobject decor = win ? GetDecorView(env, win) : nullptr;
  if (!decor) return false;

  jclass view_cls = env->GetObjectClass(decor);
  jmethodID get_root_insets =
      view_cls ? env->GetMethodID(view_cls, "getRootWindowInsets", "()Landroid/view/WindowInsets;")
               : nullptr;
  if (ClearException(env) || !get_root_insets) return false;

  jobject root_insets = env->CallObjectMethod(decor, get_root_insets);
  if (ClearException(env) || !root_insets) return false;

  const double density = ReadDisplayDensity(env, activity);
  jclass wi_cls = env->GetObjectClass(root_insets);
  if (ClearException(env) || !wi_cls) return false;

  if (sdk >= 30) {
    jmethodID get_insets =
        env->GetMethodID(wi_cls, "getInsets", "(I)Landroid/graphics/Insets;");
    if (ClearException(env) || !get_insets) return false;

    jobject safe_obj = env->CallObjectMethod(
        root_insets, get_insets, kInsetsTypeSystemBars | kInsetsTypeDisplayCutout);
    if (!ClearException(env) && safe_obj) {
      ReadAndroidGraphicsInsets(env, safe_obj, density, out_safe);
    }

    jobject ime_obj = env->CallObjectMethod(root_insets, get_insets, kInsetsTypeIme);
    if (!ClearException(env) && ime_obj) {
      ReadAndroidGraphicsInsets(env, ime_obj, density, out_keyboard);
    }
    return true;
  }

  // API 23..29 fallback.
  jmethodID get_top = env->GetMethodID(wi_cls, "getSystemWindowInsetTop", "()I");
  jmethodID get_right = env->GetMethodID(wi_cls, "getSystemWindowInsetRight", "()I");
  jmethodID get_bottom = env->GetMethodID(wi_cls, "getSystemWindowInsetBottom", "()I");
  jmethodID get_left = env->GetMethodID(wi_cls, "getSystemWindowInsetLeft", "()I");
  if (ClearException(env) || !get_top || !get_right || !get_bottom || !get_left) {
    return false;
  }

  const jint top = env->CallIntMethod(root_insets, get_top);
  const jint right = env->CallIntMethod(root_insets, get_right);
  const jint bottom = env->CallIntMethod(root_insets, get_bottom);
  const jint left = env->CallIntMethod(root_insets, get_left);
  if (ClearException(env)) return false;

  out_safe = ScaleEdgeInsets(top, right, bottom, left, density);

  if (sdk >= 28) {
    jmethodID get_cutout =
        env->GetMethodID(wi_cls, "getDisplayCutout", "()Landroid/view/DisplayCutout;");
    if (!ClearException(env) && get_cutout) {
      jobject cutout = env->CallObjectMethod(root_insets, get_cutout);
      if (!ClearException(env) && cutout) {
        jclass cut_cls = env->GetObjectClass(cutout);
        jmethodID ct = cut_cls ? env->GetMethodID(cut_cls, "getSafeInsetTop", "()I") : nullptr;
        jmethodID cr = cut_cls ? env->GetMethodID(cut_cls, "getSafeInsetRight", "()I") : nullptr;
        jmethodID cb = cut_cls ? env->GetMethodID(cut_cls, "getSafeInsetBottom", "()I") : nullptr;
        jmethodID cl = cut_cls ? env->GetMethodID(cut_cls, "getSafeInsetLeft", "()I") : nullptr;
        if (!ClearException(env) && ct && cr && cb && cl) {
          EdgeInsets cut_insets = ScaleEdgeInsets(
              env->CallIntMethod(cutout, ct), env->CallIntMethod(cutout, cr),
              env->CallIntMethod(cutout, cb), env->CallIntMethod(cutout, cl), density);
          if (!ClearException(env)) {
            out_safe = MergeMaxEdgeInsets(out_safe, cut_insets);
          }
        }
      }
    }
  }
  return true;
}

void PublishAndroidInsets(EdgeInsets next_safe, EdgeInsets next_kb) {
  WindowId target_id = IdAllocator::kInvalidId;
  bool changed = false;
  {
    auto& state = PolicyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    changed = !EdgeInsetsAlmostEqual(state.safe_area_insets, next_safe) ||
              !EdgeInsetsAlmostEqual(state.keyboard_insets, next_kb);
    state.safe_area_insets = next_safe;
    state.keyboard_insets = next_kb;
    target_id = state.activity_window_id;
  }
  if (!changed) return;

  if (target_id == IdAllocator::kInvalidId) {
    auto all = nativeapi::WindowRegistry::GetInstance().GetAll();
    if (!all.empty()) {
      target_id = all.front()->GetId();
    }
  }
  if (target_id != IdAllocator::kInvalidId) {
    WindowSafeAreaInsetsChangedEvent event(target_id, next_safe, next_kb);
    nativeapi::android::EmitWindowEvent(event);
  }
}

void EnsureAndroidWindowHandlersInstalled() {
  auto& state = PolicyState();
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.handlers_installed) return;
    state.handlers_installed = true;
  }

  AddWindowInsetsHandler([](JNIEnv*,
                            jobject,
                            double safe_top,
                            double safe_right,
                            double safe_bottom,
                            double safe_left,
                            double kb_top,
                            double kb_right,
                            double kb_bottom,
                            double kb_left) {
    const EdgeInsets safe = ScaleEdgeInsets(safe_top, safe_right, safe_bottom, safe_left, 1.0);
    const EdgeInsets kb = ScaleEdgeInsets(kb_top, kb_right, kb_bottom, kb_left, 1.0);
    PublishAndroidInsets(safe, kb);
  });

  AddConfigurationChangedHandler([](JNIEnv* env, jobject) {
    if (!env) return;
    if (env->PushLocalFrame(32) != JNI_OK) {
      ClearException(env);
      return;
    }
    jobject activity = AcquireCurrentActivity(env);
    if (activity) {
      EdgeInsets safe{0.0, 0.0, 0.0, 0.0};
      EdgeInsets kb{0.0, 0.0, 0.0, 0.0};
      if (QueryLiveWindowInsets(env, activity, safe, kb)) {
        PublishAndroidInsets(safe, kb);
      }
    }
    env->PopLocalFrame(nullptr);
  });

  AddActivityLifecycleHandler([](JNIEnv* env, jobject activity,
                                 nativeapi::android::ActivityLifecycle event) {
    if (event == nativeapi::android::ActivityLifecycle::Destroyed) {
      if (env && activity && env->PushLocalFrame(16) == JNI_OK) {
        jobject win = GetActivityWindow(env, activity);
        if (win) {
          jclass win_cls = env->GetObjectClass(win);
          jmethodID clear_flags =
              win_cls ? env->GetMethodID(win_cls, "clearFlags", "(I)V") : nullptr;
          if (!ClearException(env) && clear_flags) {
            env->CallVoidMethod(win, clear_flags, kFlagKeepScreenOn);
            ClearException(env);
          }
        }
        env->PopLocalFrame(nullptr);
      }
      auto& s = PolicyState();
      std::lock_guard<std::mutex> lock(s.mutex);
      s.keep_screen_on = false;
    }
  });
}

void RequestInstallHostInsetsListener(JNIEnv* env, jobject activity) {
  if (!env || !activity) return;
  jclass host_cls = nativeapi::android::AcquireHostClass(env);
  if (!host_cls) return;
  jmethodID install =
      env->GetStaticMethodID(host_cls, "installWindowInsetsListener", "(Landroid/app/Activity;)V");
  if (!ClearException(env) && install) {
    env->CallStaticVoidMethod(host_cls, install, activity);
    ClearException(env);
  }
  env->DeleteLocalRef(host_cls);
}

bool RunWithCurrentActivityOnUi(const std::function<bool(JNIEnv*, jobject)>& fn) {
  if (!IsInitialized()) return false;
  EnsureAndroidWindowHandlersInstalled();
  bool ok = false;
  const bool ran = RunSync([&] {
    Environment env;
    if (!env) return;
    jobject activity = AcquireCurrentActivity(env.get());
    if (!activity) return;
    ok = fn(env.get(), activity);
  });
  return ran && ok;
}

WindowId AllocateActivityWindowId() {
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.activity_window_id == IdAllocator::kInvalidId) {
    state.activity_window_id = IdAllocator::Allocate<Window>();
  }
  return state.activity_window_id;
}

}  // namespace

namespace nativeapi {

namespace android {

std::shared_ptr<Window> GetOrCreateActivityWindow() {
  if (!IsInitialized()) return nullptr;
  EnsureAndroidWindowHandlersInstalled();
  bool has_activity = false;
  RunSync([&] {
    Environment env;
    if (!env) return;
    jobject activity = AcquireCurrentActivity(env.get());
    if (activity) {
      has_activity = true;
      RequestInstallHostInsetsListener(env.get(), activity);
    }
  });
  if (!has_activity) return nullptr;

  const WindowId id = AllocateActivityWindowId();
  if (id == IdAllocator::kInvalidId) return nullptr;
  if (auto existing = WindowRegistry::GetInstance().Get(id)) {
    return existing;
  }
  auto window = std::make_shared<Window>();
  WindowRegistry::GetInstance().Add(id, window);
  return window;
}

}  // namespace android

class Window::Impl {
 public:
  explicit Impl(ANativeWindow* window, bool bind_activity)
      : native_window_(window), activity_bound_(bind_activity) {}
  ANativeWindow* native_window_;
  bool activity_bound_;
};

Window::Window() : pimpl_(std::make_unique<Impl>(nullptr, android::IsInitialized())) {
  if (pimpl_->activity_bound_) {
    EnsureAndroidWindowHandlersInstalled();
    AllocateActivityWindowId();
  }
}

Window::Window(void* window)
    : pimpl_(std::make_unique<Impl>(static_cast<ANativeWindow*>(window), false)) {
  if (android::IsInitialized()) {
    EnsureAndroidWindowHandlersInstalled();
  }
}

Window::~Window() {
  ShutdownEmitter();
}

WindowId Window::GetId() const {
  if (pimpl_->native_window_) {
    static std::unordered_map<ANativeWindow*, WindowId> window_id_map;
    static std::mutex map_mutex;

    std::lock_guard<std::mutex> lock(map_mutex);
    auto it = window_id_map.find(pimpl_->native_window_);
    if (it != window_id_map.end())
      return it->second;

    WindowId new_id = IdAllocator::Allocate<Window>();
    if (new_id != IdAllocator::kInvalidId)
      window_id_map[pimpl_->native_window_] = new_id;
    return new_id;
  }

  if (pimpl_->activity_bound_ || android::IsInitialized()) {
    return AllocateActivityWindowId();
  }
  return IdAllocator::kInvalidId;
}

void Window::Focus() {}
void Window::Blur() {}
bool Window::IsFocused() const {
  return pimpl_->native_window_ != nullptr || android::IsActive();
}

void Window::Show() {}
void Window::ShowInactive() {
  if (pimpl_->native_window_)
    Show();
}
void Window::Hide() {}
bool Window::IsVisible() const {
  return pimpl_->native_window_ != nullptr || android::IsActive();
}

void Window::Minimize() {}
void Window::Restore() {}
bool Window::IsMinimized() const { return false; }

void Window::SetFullScreen(bool) {}
bool Window::IsFullScreen() const { return false; }

void Window::SetBounds(Rectangle) {}

Rectangle Window::GetBounds() const {
  Size size = GetSize();
  return Rectangle{0.0, 0.0, size.width, size.height};
}

void Window::SetSize(Size, bool) {}

Size Window::GetSize() const {
  if (!pimpl_->native_window_)
    return Size{0.0, 0.0};

  int32_t width = ANativeWindow_getWidth(pimpl_->native_window_);
  int32_t height = ANativeWindow_getHeight(pimpl_->native_window_);
  if (width < 0 || height < 0) {
    NATIVEAPI_LOG_WARN("Window", "ANativeWindow_getWidth/Height failed: width="
                                     << width << " height=" << height);
  }
  return Size{static_cast<double>(width), static_cast<double>(height)};
}

Point Window::ClientToScreen(Point client_point) const {
  return pimpl_->native_window_ ? client_point : Point{0.0, 0.0};
}

Point Window::ScreenToClient(Point screen_point) const {
  return pimpl_->native_window_ ? screen_point : Point{0.0, 0.0};
}

double Window::GetScaleFactor() const {
  double density = 1.0;
  RunWithCurrentActivityOnUi([&](JNIEnv* env, jobject activity) {
    density = ReadDisplayDensity(env, activity);
    return true;
  });
  return (std::isfinite(density) && density > 0.0) ? density : 1.0;
}

void Window::SetPosition(Point) {}
Point Window::GetPosition() const { return Point{0, 0}; }
void Window::Center() {}

void Window::SetTitle(std::string) {}
std::string Window::GetTitle() const { return ""; }

EdgeInsets Window::GetSafeAreaInsets() const {
  EdgeInsets safe{0.0, 0.0, 0.0, 0.0};
  EdgeInsets kb{0.0, 0.0, 0.0, 0.0};
  const bool live = RunWithCurrentActivityOnUi([&](JNIEnv* env, jobject activity) {
    return QueryLiveWindowInsets(env, activity, safe, kb);
  });
  if (live) {
    auto& state = PolicyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.safe_area_insets = safe;
    return safe;
  }
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.safe_area_insets;
}

EdgeInsets Window::GetKeyboardInsets() const {
  EdgeInsets safe{0.0, 0.0, 0.0, 0.0};
  EdgeInsets kb{0.0, 0.0, 0.0, 0.0};
  bool has_live_ime = false;
  const bool live = RunWithCurrentActivityOnUi([&](JNIEnv* env, jobject activity) {
    has_live_ime = GetAndroidSdkInt(env) >= 30;
    return QueryLiveWindowInsets(env, activity, safe, kb);
  });
  if (live && has_live_ime) {
    auto& state = PolicyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.keyboard_insets = kb;
    return kb;
  }
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.keyboard_insets;
}

bool Window::SetEdgeToEdge(bool is_edge_to_edge) {
  return RunWithCurrentActivityOnUi([is_edge_to_edge](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    jobject decor = win ? GetDecorView(env, win) : nullptr;
    if (!win || !decor) return false;

    const jint sdk = GetAndroidSdkInt(env);
    jclass win_cls = env->GetObjectClass(win);
    jclass view_cls = env->GetObjectClass(decor);
    if (ClearException(env) || !win_cls || !view_cls) return false;

    bool applied = false;
    if (sdk >= 30) {
      jmethodID set_fits = env->GetMethodID(win_cls, "setDecorFitsSystemWindows", "(Z)V");
      if (!ClearException(env) && set_fits) {
        env->CallVoidMethod(win, set_fits, is_edge_to_edge ? JNI_FALSE : JNI_TRUE);
        applied = !ClearException(env);
      }
    } else {
      jmethodID get_vis = env->GetMethodID(view_cls, "getSystemUiVisibility", "()I");
      jmethodID set_vis = env->GetMethodID(view_cls, "setSystemUiVisibility", "(I)V");
      if (!ClearException(env) && get_vis && set_vis) {
        jint vis = env->CallIntMethod(decor, get_vis);
        if (!ClearException(env)) {
          const jint edge_flags = kSystemUiFlagLayoutStable | kSystemUiFlagLayoutFullscreen |
                                  kSystemUiFlagLayoutHideNavigation;
          vis = is_edge_to_edge ? (vis | edge_flags) : (vis & ~edge_flags);
          env->CallVoidMethod(decor, set_vis, vis);
          applied = !ClearException(env);
        }
      }
    }

    if (applied && is_edge_to_edge) {
      jmethodID add_flags = env->GetMethodID(win_cls, "addFlags", "(I)V");
      if (!ClearException(env) && add_flags) {
        env->CallVoidMethod(win, add_flags, kFlagDrawsSystemBarBackgrounds);
        ClearException(env);
      }
      jmethodID set_status = env->GetMethodID(win_cls, "setStatusBarColor", "(I)V");
      if (!ClearException(env) && set_status) {
        env->CallVoidMethod(win, set_status, static_cast<jint>(0));
        ClearException(env);
      }
      jmethodID set_nav = env->GetMethodID(win_cls, "setNavigationBarColor", "(I)V");
      if (!ClearException(env) && set_nav) {
        env->CallVoidMethod(win, set_nav, static_cast<jint>(0));
        ClearException(env);
      }
    }

    if (applied) {
      jmethodID req_insets = env->GetMethodID(view_cls, "requestApplyInsets", "()V");
      if (!ClearException(env) && req_insets) {
        env->CallVoidMethod(decor, req_insets);
        ClearException(env);
      }
      auto& state = PolicyState();
      std::lock_guard<std::mutex> lock(state.mutex);
      state.edge_to_edge = is_edge_to_edge;
    }
    return applied;
  });
}

bool Window::IsEdgeToEdge() const {
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.edge_to_edge;
}

bool Window::SetSystemBarContentBrightness(Brightness brightness) {
  if (!IsValidBrightness(brightness)) {
    return false;
  }
  return RunWithCurrentActivityOnUi([brightness](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    jobject decor = win ? GetDecorView(env, win) : nullptr;
    if (!win || !decor) return false;

    // Brightness::Dark requests dark foreground icons (Android's LIGHT bar appearance).
    bool want_dark_content = false;
    if (brightness == Brightness::Dark) {
      want_dark_content = true;
    } else if (brightness == Brightness::Light) {
      want_dark_content = false;
    } else {
      want_dark_content = !IsSystemNightMode(env, activity);
    }

    const jint sdk = GetAndroidSdkInt(env);
    bool applied = false;
    if (sdk >= 30) {
      jclass win_cls = env->GetObjectClass(win);
      jmethodID get_ctrl = win_cls ? env->GetMethodID(win_cls, "getInsetsController",
                                                      "()Landroid/view/WindowInsetsController;")
                                   : nullptr;
      if (!ClearException(env) && get_ctrl) {
        jobject controller = env->CallObjectMethod(win, get_ctrl);
        if (!ClearException(env) && controller) {
          jclass ctrl_cls = env->GetObjectClass(controller);
          jmethodID set_app =
              ctrl_cls ? env->GetMethodID(ctrl_cls, "setSystemBarsAppearance", "(II)V") : nullptr;
          if (!ClearException(env) && set_app) {
            const jint mask = kAppearanceLightStatusBars | kAppearanceLightNavigationBars;
            const jint appearance = want_dark_content ? mask : 0;
            env->CallVoidMethod(controller, set_app, appearance, mask);
            applied = !ClearException(env);
          }
        }
      }
    } else if (sdk >= 23) {
      jclass view_cls = env->GetObjectClass(decor);
      jmethodID get_vis =
          view_cls ? env->GetMethodID(view_cls, "getSystemUiVisibility", "()I") : nullptr;
      jmethodID set_vis =
          view_cls ? env->GetMethodID(view_cls, "setSystemUiVisibility", "(I)V") : nullptr;
      if (!ClearException(env) && get_vis && set_vis) {
        jint vis = env->CallIntMethod(decor, get_vis);
        if (!ClearException(env)) {
          jint flags = kSystemUiFlagLightStatusBar;
          if (sdk >= 26) {
            flags |= kSystemUiFlagLightNavigationBar;
          }
          vis = want_dark_content ? (vis | flags) : (vis & ~flags);
          env->CallVoidMethod(decor, set_vis, vis);
          applied = !ClearException(env);
        }
      }
    }

    if (applied) {
      auto& state = PolicyState();
      std::lock_guard<std::mutex> lock(state.mutex);
      state.system_bar_content_brightness = brightness;
    }
    return applied;
  });
}

Brightness Window::GetSystemBarContentBrightness() const {
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.system_bar_content_brightness;
}

bool Window::SetKeepScreenOn(bool is_keep_screen_on) {
  return RunWithCurrentActivityOnUi([is_keep_screen_on](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    if (!win) return false;
    jclass win_cls = env->GetObjectClass(win);
    if (ClearException(env) || !win_cls) return false;
    jmethodID method =
        env->GetMethodID(win_cls, is_keep_screen_on ? "addFlags" : "clearFlags", "(I)V");
    if (ClearException(env) || !method) return false;
    env->CallVoidMethod(win, method, kFlagKeepScreenOn);
    if (ClearException(env)) return false;

    auto& state = PolicyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.keep_screen_on = is_keep_screen_on;
    return true;
  });
}

bool Window::IsKeepScreenOn() const {
  bool result = false;
  const bool queried = RunWithCurrentActivityOnUi([&result](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    if (!win) return false;
    jclass win_cls = env->GetObjectClass(win);
    jmethodID get_attrs =
        win_cls ? env->GetMethodID(win_cls, "getAttributes",
                                   "()Landroid/view/WindowManager$LayoutParams;")
                : nullptr;
    if (ClearException(env) || !get_attrs) return false;
    jobject attrs = env->CallObjectMethod(win, get_attrs);
    if (ClearException(env) || !attrs) return false;
    jclass attrs_cls = env->GetObjectClass(attrs);
    jfieldID flags_f = attrs_cls ? env->GetFieldID(attrs_cls, "flags", "I") : nullptr;
    if (ClearException(env) || !flags_f) return false;
    const jint flags = env->GetIntField(attrs, flags_f);
    if (ClearException(env)) return false;
    result = (flags & kFlagKeepScreenOn) != 0;
    return true;
  });
  if (queried) return result;
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.keep_screen_on;
}

bool Window::SetPreferredOrientation(WindowOrientation orientation) {
  int android_orientation = -1;
  if (!WindowOrientationToAndroidScreenOrientation(orientation, android_orientation)) {
    return false;
  }
  return RunWithCurrentActivityOnUi(
      [orientation, android_orientation](JNIEnv* env, jobject activity) -> bool {
        jclass cls = env->GetObjectClass(activity);
        if (ClearException(env) || !cls) return false;
        jmethodID set_orient = env->GetMethodID(cls, "setRequestedOrientation", "(I)V");
        if (ClearException(env) || !set_orient) return false;
        env->CallVoidMethod(activity, set_orient, static_cast<jint>(android_orientation));
        if (ClearException(env)) return false;

        auto& state = PolicyState();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.preferred_orientation = orientation;
        return true;
      });
}

WindowOrientation Window::GetPreferredOrientation() const {
  WindowOrientation result = WindowOrientation::Unspecified;
  const bool queried = RunWithCurrentActivityOnUi([&result](JNIEnv* env, jobject activity) -> bool {
    jclass cls = env->GetObjectClass(activity);
    if (ClearException(env) || !cls) return false;
    jmethodID get_orient = env->GetMethodID(cls, "getRequestedOrientation", "()I");
    if (ClearException(env) || !get_orient) return false;
    const jint value = env->CallIntMethod(activity, get_orient);
    if (ClearException(env)) return false;
    result = AndroidScreenOrientationToWindowOrientation(static_cast<int>(value));
    return true;
  });
  if (queried) return result;
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.preferred_orientation;
}

bool Window::SetScreenLuminance(double luminance) {
  double normalized = -1.0;
  if (!NormalizeScreenLuminance(luminance, normalized)) {
    return false;
  }
  return RunWithCurrentActivityOnUi([normalized](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    if (!win) return false;
    jclass win_cls = env->GetObjectClass(win);
    jmethodID get_attrs =
        win_cls ? env->GetMethodID(win_cls, "getAttributes",
                                   "()Landroid/view/WindowManager$LayoutParams;")
                : nullptr;
    jmethodID set_attrs =
        win_cls ? env->GetMethodID(win_cls, "setAttributes",
                                   "(Landroid/view/WindowManager$LayoutParams;)V")
                : nullptr;
    if (ClearException(env) || !get_attrs || !set_attrs) return false;

    jobject attrs = env->CallObjectMethod(win, get_attrs);
    if (ClearException(env) || !attrs) return false;
    jclass attrs_cls = env->GetObjectClass(attrs);
    jfieldID brightness_f =
        attrs_cls ? env->GetFieldID(attrs_cls, "screenBrightness", "F") : nullptr;
    if (ClearException(env) || !brightness_f) return false;

    env->SetFloatField(attrs, brightness_f, static_cast<jfloat>(normalized));
    if (ClearException(env)) return false;
    env->CallVoidMethod(win, set_attrs, attrs);
    if (ClearException(env)) return false;

    auto& state = PolicyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.screen_luminance = normalized;
    return true;
  });
}

double Window::GetScreenLuminance() const {
  double result = -1.0;
  const bool queried = RunWithCurrentActivityOnUi([&result](JNIEnv* env, jobject activity) -> bool {
    jobject win = GetActivityWindow(env, activity);
    if (!win) return false;
    jclass win_cls = env->GetObjectClass(win);
    jmethodID get_attrs =
        win_cls ? env->GetMethodID(win_cls, "getAttributes",
                                   "()Landroid/view/WindowManager$LayoutParams;")
                : nullptr;
    if (ClearException(env) || !get_attrs) return false;
    jobject attrs = env->CallObjectMethod(win, get_attrs);
    if (ClearException(env) || !attrs) return false;
    jclass attrs_cls = env->GetObjectClass(attrs);
    jfieldID brightness_f =
        attrs_cls ? env->GetFieldID(attrs_cls, "screenBrightness", "F") : nullptr;
    if (ClearException(env) || !brightness_f) return false;
    const jfloat raw = env->GetFloatField(attrs, brightness_f);
    if (ClearException(env)) return false;

    if (std::isfinite(raw) && raw >= 0.0f) {
      result = std::clamp(static_cast<double>(raw), 0.0, 1.0);
      return true;
    }

    // No window-level override active; attempt to read Settings.System screen_brightness.
    jclass act_cls = env->GetObjectClass(activity);
    jmethodID get_cr =
        act_cls ? env->GetMethodID(act_cls, "getContentResolver",
                                   "()Landroid/content/ContentResolver;")
                : nullptr;
    jobject cr = (!ClearException(env) && get_cr) ? env->CallObjectMethod(activity, get_cr)
                                                  : nullptr;
    if (!ClearException(env) && cr) {
      jclass settings_cls = env->FindClass("android/provider/Settings$System");
      jmethodID get_int =
          (!ClearException(env) && settings_cls)
              ? env->GetStaticMethodID(settings_cls, "getInt",
                                       "(Landroid/content/ContentResolver;Ljava/lang/String;I)I")
              : nullptr;
      jstring key = (!ClearException(env) && get_int) ? ToJavaString(env, "screen_brightness")
                                                      : nullptr;
      if (key) {
        const jint sys_val = env->CallStaticIntMethod(settings_cls, get_int, cr, key, -1);
        if (!ClearException(env) && sys_val >= 0) {
          result = std::clamp(static_cast<double>(sys_val) / 255.0, 0.0, 1.0);
        }
      }
    }
    return true;
  });
  if (queried) return result;
  auto& state = PolicyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.screen_luminance;
}

void* Window::GetNativeObjectInternal() const {
  return static_cast<void*>(pimpl_->native_window_);
}

#define NATIVEAPI_WINDOW_CUSTOM_MOBILE_POLICIES
#include "../shared/stubs/window_desktop_noop.inl"

}  // namespace nativeapi
