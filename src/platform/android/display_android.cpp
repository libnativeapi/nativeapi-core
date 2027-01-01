#include "../../display.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>

#include <cmath>
#include <cstdint>
#include <string>

namespace nativeapi {
namespace {

constexpr int kDefaultDisplayId = 0;

int DecodeDisplayId(void* token) {
  const auto encoded = reinterpret_cast<uintptr_t>(token);
  if (encoded == 0) {
    return kDefaultDisplayId;
  }
  return static_cast<int>(encoded - 1);
}

std::string SafeFromJavaString(JNIEnv* env, jstring value) {
  if (!env || !value) {
    return "";
  }
  try {
    return android::FromJavaString(env, value);
  } catch (...) {
    android::ClearException(env);
    return "";
  }
}

struct AndroidDisplaySnapshot {
  bool valid = false;
  std::string name;
  double width_dp = 0.0;
  double height_dp = 0.0;
  Rectangle work_area{0.0, 0.0, 0.0, 0.0};
  double density = 1.0;
  int refresh_rate = 60;
  DisplayOrientation orientation = DisplayOrientation::kPortrait;
};

jobject AcquireAndroidDisplayObject(JNIEnv* env, jobject context, int display_id) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_service =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSystemService",
                                 "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  if (ctx_cls) {
    env->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring svc_name = env->NewStringUTF("display");
  jobject dm = svc_name ? env->CallObjectMethod(context, get_service, svc_name) : nullptr;
  if (svc_name) {
    env->DeleteLocalRef(svc_name);
  }
  if (android::ClearException(env) || !dm) {
    return nullptr;
  }
  jclass dm_cls = env->GetObjectClass(dm);
  jmethodID get_display =
      dm_cls ? env->GetMethodID(dm_cls, "getDisplay", "(I)Landroid/view/Display;") : nullptr;
  if (dm_cls) {
    env->DeleteLocalRef(dm_cls);
  }
  jobject display = nullptr;
  if (!android::ClearException(env) && get_display) {
    display = env->CallObjectMethod(dm, get_display, static_cast<jint>(display_id));
    if (android::ClearException(env)) {
      display = nullptr;
    }
  }
  env->DeleteLocalRef(dm);
  return display;
}

bool QueryWindowMetricsApi30(JNIEnv* env,
                             jobject context,
                             double density,
                             double& out_width_dp,
                             double& out_height_dp,
                             Rectangle& out_work_area) {
  if (android_get_device_api_level() < 30 || !env || !context || density <= 0.0) {
    return false;
  }
  // WindowManager.getMaximumWindowMetrics / getCurrentWindowMetrics require an
  // Activity or visual context. Prefer the current Activity when available.
  jobject activity = android::AcquireCurrentActivity(env);
  jobject wm_context = activity ? activity : context;

  jclass ctx_cls = env->GetObjectClass(wm_context);
  jmethodID get_service =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSystemService",
                                 "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  if (ctx_cls) {
    env->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env) || !get_service) {
    if (activity) env->DeleteLocalRef(activity);
    return false;
  }

  jstring wm_name = env->NewStringUTF("window");
  jobject wm = wm_name ? env->CallObjectMethod(wm_context, get_service, wm_name) : nullptr;
  if (wm_name) {
    env->DeleteLocalRef(wm_name);
  }
  if (activity) {
    env->DeleteLocalRef(activity);
  }
  if (android::ClearException(env) || !wm) {
    return false;
  }

  bool ok = false;
  jclass wm_cls = env->GetObjectClass(wm);
  jmethodID get_max_metrics =
      wm_cls ? env->GetMethodID(wm_cls, "getMaximumWindowMetrics", "()Landroid/view/WindowMetrics;")
             : nullptr;
  jmethodID get_cur_metrics =
      wm_cls ? env->GetMethodID(wm_cls, "getCurrentWindowMetrics", "()Landroid/view/WindowMetrics;")
             : nullptr;
  if (wm_cls) {
    env->DeleteLocalRef(wm_cls);
  }

  if (!android::ClearException(env) && get_max_metrics) {
    jobject max_metrics = env->CallObjectMethod(wm, get_max_metrics);
    if (!android::ClearException(env) && max_metrics) {
      jclass metrics_cls = env->GetObjectClass(max_metrics);
      jmethodID get_bounds =
          metrics_cls ? env->GetMethodID(metrics_cls, "getBounds", "()Landroid/graphics/Rect;")
                      : nullptr;
      if (metrics_cls) {
        env->DeleteLocalRef(metrics_cls);
      }
      if (!android::ClearException(env) && get_bounds) {
        jobject rect = env->CallObjectMethod(max_metrics, get_bounds);
        if (!android::ClearException(env) && rect) {
          jclass rect_cls = env->GetObjectClass(rect);
          jmethodID width_m = rect_cls ? env->GetMethodID(rect_cls, "width", "()I") : nullptr;
          jmethodID height_m = rect_cls ? env->GetMethodID(rect_cls, "height", "()I") : nullptr;
          if (rect_cls) {
            env->DeleteLocalRef(rect_cls);
          }
          if (!android::ClearException(env) && width_m && height_m) {
            const jint px_w = env->CallIntMethod(rect, width_m);
            const jint px_h = env->CallIntMethod(rect, height_m);
            if (!android::ClearException(env) && px_w > 0 && px_h > 0) {
              out_width_dp = static_cast<double>(px_w) / density;
              out_height_dp = static_cast<double>(px_h) / density;
              out_work_area = Rectangle{0.0, 0.0, out_width_dp, out_height_dp};
              ok = true;
            }
          }
          env->DeleteLocalRef(rect);
        }
      }
      env->DeleteLocalRef(max_metrics);
    }
  }

  // Refine work_area using current WindowMetrics minus systemBars + displayCutout insets.
  if (ok && get_cur_metrics) {
    jobject cur_metrics = env->CallObjectMethod(wm, get_cur_metrics);
    if (!android::ClearException(env) && cur_metrics) {
      jclass metrics_cls = env->GetObjectClass(cur_metrics);
      jmethodID get_insets =
          metrics_cls
              ? env->GetMethodID(metrics_cls, "getWindowInsets", "()Landroid/view/WindowInsets;")
              : nullptr;
      if (metrics_cls) {
        env->DeleteLocalRef(metrics_cls);
      }
      if (!android::ClearException(env) && get_insets) {
        jobject win_insets = env->CallObjectMethod(cur_metrics, get_insets);
        if (!android::ClearException(env) && win_insets) {
          jclass type_cls = env->FindClass("android/view/WindowInsets$Type");
          jmethodID sys_bars =
              type_cls ? env->GetStaticMethodID(type_cls, "systemBars", "()I") : nullptr;
          jmethodID cutout =
              type_cls ? env->GetStaticMethodID(type_cls, "displayCutout", "()I") : nullptr;
          jint mask = 0;
          if (!android::ClearException(env) && sys_bars && cutout) {
            mask = env->CallStaticIntMethod(type_cls, sys_bars) |
                   env->CallStaticIntMethod(type_cls, cutout);
            if (android::ClearException(env)) {
              mask = 0;
            }
          }
          if (type_cls) {
            env->DeleteLocalRef(type_cls);
          }
          if (mask != 0) {
            jclass wi_cls = env->GetObjectClass(win_insets);
            jmethodID get_ignoring =
                wi_cls ? env->GetMethodID(wi_cls, "getInsetsIgnoringVisibility",
                                          "(I)Landroid/graphics/Insets;")
                       : nullptr;
            if (wi_cls) {
              env->DeleteLocalRef(wi_cls);
            }
            if (!android::ClearException(env) && get_ignoring) {
              jobject insets = env->CallObjectMethod(win_insets, get_ignoring, mask);
              if (!android::ClearException(env) && insets) {
                jclass in_cls = env->GetObjectClass(insets);
                jfieldID f_left = in_cls ? env->GetFieldID(in_cls, "left", "I") : nullptr;
                jfieldID f_top = in_cls ? env->GetFieldID(in_cls, "top", "I") : nullptr;
                jfieldID f_right = in_cls ? env->GetFieldID(in_cls, "right", "I") : nullptr;
                jfieldID f_bottom = in_cls ? env->GetFieldID(in_cls, "bottom", "I") : nullptr;
                if (in_cls) {
                  env->DeleteLocalRef(in_cls);
                }
                if (!android::ClearException(env) && f_left && f_top && f_right && f_bottom) {
                  const double left = static_cast<double>(env->GetIntField(insets, f_left)) / density;
                  const double top = static_cast<double>(env->GetIntField(insets, f_top)) / density;
                  const double right = static_cast<double>(env->GetIntField(insets, f_right)) / density;
                  const double bottom =
                      static_cast<double>(env->GetIntField(insets, f_bottom)) / density;
                  if (!android::ClearException(env)) {
                    const double w = out_width_dp - left - right;
                    const double h = out_height_dp - top - bottom;
                    if (w > 0.0 && h > 0.0) {
                      out_work_area = Rectangle{left, top, w, h};
                    }
                  }
                }
                env->DeleteLocalRef(insets);
              }
            }
          }
          env->DeleteLocalRef(win_insets);
        }
      }
      env->DeleteLocalRef(cur_metrics);
    }
  }

  env->DeleteLocalRef(wm);
  return ok;
}

AndroidDisplaySnapshot QueryAndroidDisplay(int display_id) {
  AndroidDisplaySnapshot snap;
  android::Environment env;
  if (!env) {
    return snap;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return snap;
  }

  jobject display = AcquireAndroidDisplayObject(env.get(), context, display_id);
  if (!display) {
    return snap;
  }

  jclass display_cls = env.get()->GetObjectClass(display);
  if (android::ClearException(env.get()) || !display_cls) {
    env.get()->DeleteLocalRef(display);
    return snap;
  }

  snap.valid = true;

  // Name
  jmethodID get_name = env.get()->GetMethodID(display_cls, "getName", "()Ljava/lang/String;");
  if (!android::ClearException(env.get()) && get_name) {
    auto jname = static_cast<jstring>(env.get()->CallObjectMethod(display, get_name));
    if (!android::ClearException(env.get()) && jname) {
      snap.name = SafeFromJavaString(env.get(), jname);
      env.get()->DeleteLocalRef(jname);
    }
  }
  if (snap.name.empty()) {
    snap.name = "Display " + std::to_string(display_id);
  }

  // Refresh rate (supports 90Hz / 120Hz / 144Hz high-refresh panels)
  jmethodID get_refresh = env.get()->GetMethodID(display_cls, "getRefreshRate", "()F");
  if (!android::ClearException(env.get()) && get_refresh) {
    const jfloat rate = env.get()->CallFloatMethod(display, get_refresh);
    if (!android::ClearException(env.get()) && rate > 0.0f) {
      snap.refresh_rate = static_cast<int>(std::lround(rate));
    }
  }

  // Rotation
  jmethodID get_rotation = env.get()->GetMethodID(display_cls, "getRotation", "()I");
  if (!android::ClearException(env.get()) && get_rotation) {
    const jint rot = env.get()->CallIntMethod(display, get_rotation);
    if (!android::ClearException(env.get())) {
      switch (rot) {
        case 1:  // Surface.ROTATION_90
          snap.orientation = DisplayOrientation::kLandscape;
          break;
        case 2:  // Surface.ROTATION_180
          snap.orientation = DisplayOrientation::kPortraitFlipped;
          break;
        case 3:  // Surface.ROTATION_270
          snap.orientation = DisplayOrientation::kLandscapeFlipped;
          break;
        case 0:  // Surface.ROTATION_0
        default:
          snap.orientation = DisplayOrientation::kPortrait;
          break;
      }
    }
  }

  // DisplayMetrics via createDisplayContext(display).getResources().getDisplayMetrics()
  // and Display.getRealMetrics / getMetrics for physical & usable bounds.
  jclass dm_cls = env.get()->FindClass("android/util/DisplayMetrics");
  if (!android::ClearException(env.get()) && dm_cls) {
    jmethodID dm_ctor = env.get()->GetMethodID(dm_cls, "<init>", "()V");
    jfieldID f_density = env.get()->GetFieldID(dm_cls, "density", "F");
    jfieldID f_width = env.get()->GetFieldID(dm_cls, "widthPixels", "I");
    jfieldID f_height = env.get()->GetFieldID(dm_cls, "heightPixels", "I");

    if (!android::ClearException(env.get()) && dm_ctor && f_density && f_width && f_height) {
      jobject real_metrics = env.get()->NewObject(dm_cls, dm_ctor);
      jobject app_metrics = env.get()->NewObject(dm_cls, dm_ctor);
      if (!android::ClearException(env.get()) && real_metrics && app_metrics) {
        jmethodID get_real_metrics =
            env.get()->GetMethodID(display_cls, "getRealMetrics", "(Landroid/util/DisplayMetrics;)V");
        if (!android::ClearException(env.get()) && get_real_metrics) {
          env.get()->CallVoidMethod(display, get_real_metrics, real_metrics);
          android::ClearException(env.get());
        }
        jmethodID get_app_metrics =
            env.get()->GetMethodID(display_cls, "getMetrics", "(Landroid/util/DisplayMetrics;)V");
        if (!android::ClearException(env.get()) && get_app_metrics) {
          env.get()->CallVoidMethod(display, get_app_metrics, app_metrics);
          android::ClearException(env.get());
        }

        const jfloat real_density = env.get()->GetFloatField(real_metrics, f_density);
        if (!android::ClearException(env.get()) && real_density > 0.0f) {
          snap.density = static_cast<double>(real_density);
        } else {
          const jfloat app_density = env.get()->GetFloatField(app_metrics, f_density);
          if (!android::ClearException(env.get()) && app_density > 0.0f) {
            snap.density = static_cast<double>(app_density);
          }
        }

        // Prefer WindowMetrics on API 30+ for the default display when available.
        bool got_window_metrics = false;
        if (display_id == kDefaultDisplayId) {
          got_window_metrics = QueryWindowMetricsApi30(
              env.get(), context, snap.density, snap.width_dp, snap.height_dp, snap.work_area);
        }

        if (!got_window_metrics) {
          const jint real_w = env.get()->GetIntField(real_metrics, f_width);
          const jint real_h = env.get()->GetIntField(real_metrics, f_height);
          const jint app_w = env.get()->GetIntField(app_metrics, f_width);
          const jint app_h = env.get()->GetIntField(app_metrics, f_height);
          android::ClearException(env.get());

          const double d = snap.density > 0.0 ? snap.density : 1.0;
          if (real_w > 0 && real_h > 0) {
            snap.width_dp = static_cast<double>(real_w) / d;
            snap.height_dp = static_cast<double>(real_h) / d;
          } else if (app_w > 0 && app_h > 0) {
            snap.width_dp = static_cast<double>(app_w) / d;
            snap.height_dp = static_cast<double>(app_h) / d;
          }

          if (app_w > 0 && app_h > 0) {
            snap.work_area =
                Rectangle{0.0, 0.0, static_cast<double>(app_w) / d, static_cast<double>(app_h) / d};
          } else {
            snap.work_area = Rectangle{0.0, 0.0, snap.width_dp, snap.height_dp};
          }
        }
      }
      if (real_metrics) env.get()->DeleteLocalRef(real_metrics);
      if (app_metrics) env.get()->DeleteLocalRef(app_metrics);
    }
    env.get()->DeleteLocalRef(dm_cls);
  }

  env.get()->DeleteLocalRef(display_cls);
  env.get()->DeleteLocalRef(display);
  return snap;
}

}  // namespace

class Display::Impl {
 public:
  explicit Impl(void* token) : token_(token), display_id_(DecodeDisplayId(token)) {}

  const DisplayId id_ = IdAllocator::Allocate<Display>();
  void* token_;
  int display_id_;
};

Display::Display(void* display) : pimpl_(std::make_unique<Impl>(display)) {}
Display::~Display() = default;

void* Display::GetNativeObjectInternal() const {
  return pimpl_->token_;
}

DisplayId Display::GetId() const {
  return pimpl_->id_;
}

std::string Display::GetName() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? snap.name : "";
}

Point Display::GetPosition() const {
  return Point{0.0, 0.0};
}

Size Display::GetSize() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? Size{snap.width_dp, snap.height_dp} : Size{0.0, 0.0};
}

Rectangle Display::GetWorkArea() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? snap.work_area : Rectangle{0.0, 0.0, 0.0, 0.0};
}

double Display::GetScaleFactor() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? snap.density : 1.0;
}

bool Display::IsPrimary() const {
  return pimpl_->display_id_ == kDefaultDisplayId;
}

DisplayOrientation Display::GetOrientation() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? snap.orientation : DisplayOrientation::kPortrait;
}

int Display::GetRefreshRate() const {
  const auto snap = QueryAndroidDisplay(pimpl_->display_id_);
  return snap.valid ? snap.refresh_rate : 0;
}

int Display::GetBitDepth() const {
  return 24;
}

}  // namespace nativeapi
