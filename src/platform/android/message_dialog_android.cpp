#include <jni.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

#include "../../dialog.h"
#include "../../foundation/log.h"
#include "../../message_dialog.h"
#include "../message_dialog_state.h"
#include "../shared/file_io_common.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

using DialogResultHandler = std::function<void(int result_code,
                                               const std::string& input_text,
                                               bool checkbox_checked)>;

struct DialogRegistry {
  std::mutex mutex;
  std::atomic<int64_t> next_token{1};
  std::unordered_map<int64_t, DialogResultHandler> pending;
};

DialogRegistry& Registry() {
  static auto* reg = new DialogRegistry();
  return *reg;
}

int64_t RegisterDialogCallback(DialogResultHandler handler) {
  auto& reg = Registry();
  const int64_t token = reg.next_token.fetch_add(1, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(reg.mutex);
  reg.pending.emplace(token, std::move(handler));
  return token;
}

DialogResultHandler TakeDialogCallback(int64_t token) {
  auto& reg = Registry();
  std::lock_guard<std::mutex> lock(reg.mutex);
  auto it = reg.pending.find(token);
  if (it == reg.pending.end()) {
    return {};
  }
  auto handler = std::move(it->second);
  reg.pending.erase(it);
  return handler;
}

MessageDialogResult MapResultCode(int code) {
  switch (code) {
    case 1:
      return MessageDialogResult::Primary;
    case 2:
      return MessageDialogResult::Secondary;
    default:
      return MessageDialogResult::Close;
  }
}

jclass FindHostClass(JNIEnv* env) {
  static std::mutex cls_mutex;
  static jclass cached_global = nullptr;
  {
    std::lock_guard<std::mutex> lock(cls_mutex);
    if (cached_global) {
      jclass local = static_cast<jclass>(env->NewLocalRef(cached_global));
      if (!android::ClearException(env) && local) {
        return local;
      }
    }
  }

  // On native/ALooper threads without a Java stack frame, env->FindClass uses
  // BootClassLoader and cannot resolve app DEX classes. Prefer loading via the
  // ApplicationContext's ClassLoader first, then fall back to FindClass.
  jclass resolved = nullptr;
  jobject ctx = android::ApplicationContext();
  if (ctx) {
    jclass ctx_cls = env->GetObjectClass(ctx);
    jmethodID get_loader =
        ctx_cls ? env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;")
                : nullptr;
    if (!android::ClearException(env) && get_loader) {
      jobject loader = env->CallObjectMethod(ctx, get_loader);
      if (!android::ClearException(env) && loader) {
        jclass loader_cls = env->GetObjectClass(loader);
        jmethodID load_cls =
            loader_cls ? env->GetMethodID(loader_cls, "loadClass",
                                          "(Ljava/lang/String;)Ljava/lang/Class;")
                       : nullptr;
        jstring cls_name = android::ToJavaString(env, "dev.nativeapi.NativeApiHost");
        if (!android::ClearException(env) && load_cls && cls_name) {
          resolved = static_cast<jclass>(env->CallObjectMethod(loader, load_cls, cls_name));
          if (android::ClearException(env)) {
            resolved = nullptr;
          }
        }
        if (cls_name) env->DeleteLocalRef(cls_name);
        if (loader_cls) env->DeleteLocalRef(loader_cls);
        env->DeleteLocalRef(loader);
      }
    }
    if (ctx_cls) env->DeleteLocalRef(ctx_cls);
  }
  if (!resolved) {
    resolved = env->FindClass("dev/nativeapi/NativeApiHost");
    if (android::ClearException(env)) {
      resolved = nullptr;
    }
  }
  if (resolved) {
    std::lock_guard<std::mutex> lock(cls_mutex);
    if (!cached_global) {
      jclass global = static_cast<jclass>(env->NewGlobalRef(resolved));
      if (!android::ClearException(env) && global) {
        cached_global = global;
      }
    }
  }
  return resolved;
}

}  // namespace

class MessageDialog::Impl {
 public:
  MessageDialogState state_;

  Impl(const std::string& title, const std::string& message)
      : title_(title),
        message_(message),
        alive_(std::make_shared<std::atomic<bool>>(true)) {}

  ~Impl() {
    alive_->store(false, std::memory_order_release);
    Close();
  }

  void SetTitle(const std::string& title) {
    title_ = title;
    RefreshExtended();
  }

  std::string GetTitle() const { return title_; }

  void SetMessage(const std::string& message) {
    message_ = message;
    RefreshExtended();
  }

  std::string GetMessage() const { return message_; }

  void RefreshExtended() {
    const int64_t token = active_token_.load(std::memory_order_acquire);
    if (token == 0 || !android::IsInitialized()) {
      return;
    }
    android::Environment env;
    if (!env) return;
    JNIEnv* jni = env.get();
    if (jni->PushLocalFrame(32) != JNI_OK) {
      android::ClearException(jni);
      return;
    }
    jclass host_cls = FindHostClass(jni);
    if (host_cls) {
      jmethodID mid = jni->GetStaticMethodID(
          host_cls, "updateMessageDialog",
          "(JLjava/lang/String;Ljava/lang/String;ZLjava/lang/String;Ljava/lang/String;ZD)Z");
      if (!android::ClearException(jni) && mid) {
        jstring j_title = android::ToJavaString(jni, title_);
        jstring j_msg = android::ToJavaString(jni, message_);
        jstring j_input = android::ToJavaString(jni, state_.input);
        jstring j_check = android::ToJavaString(jni, state_.checkbox);
        jni->CallStaticBooleanMethod(
            host_cls, mid, static_cast<jlong>(token), j_title, j_msg,
            static_cast<jboolean>(state_.input_enabled ? JNI_TRUE : JNI_FALSE), j_input, j_check,
            static_cast<jboolean>(state_.checked ? JNI_TRUE : JNI_FALSE),
            static_cast<jdouble>(state_.progress));
        android::ClearException(jni);
      }
    }
    jni->PopLocalFrame(nullptr);
  }

  void OpenAsync(std::function<void(bool)> callback) {
    auto alive = alive_;
    auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

    auto present = [this, alive, cb_shared]() {
      if (!alive->load(std::memory_order_acquire)) {
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
      if (state_.open || !android::IsInitialized()) {
        if (*cb_shared) (*cb_shared)(false);
        return;
      }

      android::Environment env;
      if (!env) {
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
      JNIEnv* jni = env.get();
      if (jni->PushLocalFrame(32) != JNI_OK) {
        android::ClearException(jni);
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
      jobject activity = android::AcquireCurrentActivity(jni);
      jclass host_cls = activity ? FindHostClass(jni) : nullptr;
      if (!activity || !host_cls) {
        NATIVEAPI_LOG_WARN("MessageDialog",
                           "Cannot show AlertDialog: missing active Activity or NativeApiHost");
        jni->PopLocalFrame(nullptr);
        if (*cb_shared) (*cb_shared)(false);
        return;
      }

      jmethodID show_mid = jni->GetStaticMethodID(
          host_cls, "showMessageDialog",
          "(Landroid/app/Activity;JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;"
          "Ljava/lang/String;Ljava/lang/String;ZLjava/lang/String;Ljava/lang/String;ZD)Z");
      if (android::ClearException(jni) || !show_mid) {
        jni->PopLocalFrame(nullptr);
        if (*cb_shared) (*cb_shared)(false);
        return;
      }

      state_.result = MessageDialogResult::None;
      const int64_t token = RegisterDialogCallback(
          [this, alive, cb_shared](int result_code, const std::string& input_text,
                                   bool checkbox_checked) {
            if (alive->load(std::memory_order_acquire)) {
              if (state_.input_enabled) {
                state_.input = input_text;
              }
              if (!state_.checkbox.empty()) {
                state_.checked = checkbox_checked;
              }
              state_.result = MapResultCode(result_code);
              state_.open = false;
              active_token_.store(0, std::memory_order_release);
            }
            file_io::DeliverOnMainOrInline([cb_shared]() {
              if (*cb_shared) (*cb_shared)(true);
            });
          });

      state_.open = true;
      active_token_.store(token, std::memory_order_release);

      jstring j_title = android::ToJavaString(jni, title_);
      jstring j_msg = android::ToJavaString(jni, message_);
      jstring j_primary = android::ToJavaString(jni, state_.primary);
      jstring j_secondary = android::ToJavaString(jni, state_.secondary);
      jstring j_close = android::ToJavaString(jni, state_.close);
      jstring j_input = android::ToJavaString(jni, state_.input);
      jstring j_checkbox = android::ToJavaString(jni, state_.checkbox);

      const jboolean shown = jni->CallStaticBooleanMethod(
          host_cls, show_mid, activity, static_cast<jlong>(token), j_title, j_msg, j_primary,
          j_secondary, j_close,
          static_cast<jboolean>(state_.input_enabled ? JNI_TRUE : JNI_FALSE), j_input, j_checkbox,
          static_cast<jboolean>(state_.checked ? JNI_TRUE : JNI_FALSE),
          static_cast<jdouble>(state_.progress));
      const bool had_exception = android::ClearException(jni);
      jni->PopLocalFrame(nullptr);
      if (had_exception || shown != JNI_TRUE) {
        (void)TakeDialogCallback(token);
        state_.open = false;
        active_token_.store(0, std::memory_order_release);
        if (*cb_shared) (*cb_shared)(false);
      }
    };

    if (android::IsMainLooperThread() || !android::IsInitialized()) {
      present();
    } else if (!android::Post(std::move(present))) {
      if (*cb_shared) (*cb_shared)(false);
    }
  }

  bool Open() {
    if (android::IsMainLooperThread() || IsMainThread()) {
      return false;
    }
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = false;
    OpenAsync([&](bool presented) {
      std::lock_guard<std::mutex> lock(mutex);
      ok = presented;
      done = true;
      cv.notify_all();
    });
    std::unique_lock<std::mutex> lock(mutex);
    cv.wait(lock, [&] { return done; });
    return ok;
  }

  bool Close() {
    const int64_t token = active_token_.load(std::memory_order_acquire);
    if (!state_.open || token == 0 || !android::IsInitialized()) {
      return false;
    }
    android::Environment env;
    if (!env) return false;
    JNIEnv* jni = env.get();
    if (jni->PushLocalFrame(16) != JNI_OK) {
      android::ClearException(jni);
      return false;
    }
    bool ok = false;
    jclass host_cls = FindHostClass(jni);
    if (host_cls) {
      jmethodID mid = jni->GetStaticMethodID(host_cls, "dismissMessageDialog", "(J)Z");
      if (!android::ClearException(jni) && mid) {
        const jboolean dismissed =
            jni->CallStaticBooleanMethod(host_cls, mid, static_cast<jlong>(token));
        ok = !android::ClearException(jni) && dismissed == JNI_TRUE;
      }
    }
    jni->PopLocalFrame(nullptr);
    return ok;
  }

 private:
  std::string title_;
  std::string message_;
  std::atomic<int64_t> active_token_{0};
  std::shared_ptr<std::atomic<bool>> alive_;
};

MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>(title, message)), modality_(DialogModality::None) {}

MessageDialog::~MessageDialog() = default;
void MessageDialog::SetTitle(const std::string& title) { pimpl_->SetTitle(title); }
std::string MessageDialog::GetTitle() const { return pimpl_->GetTitle(); }
void MessageDialog::SetMessage(const std::string& message) { pimpl_->SetMessage(message); }
std::string MessageDialog::GetMessage() const { return pimpl_->GetMessage(); }
DialogModality MessageDialog::GetModality() const { return modality_; }
void MessageDialog::SetModality(DialogModality modality) { modality_ = modality; }
bool MessageDialog::Open() { return pimpl_->Open(); }
void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  pimpl_->OpenAsync(std::move(callback));
}
bool MessageDialog::Close() { return pimpl_->Close(); }
bool MessageDialog::IsExtendedSupported() { return true; }
#include "../message_dialog_extensions.inc"

}  // namespace nativeapi

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchMessageDialogResult(JNIEnv* env,
                                                                   jclass,
                                                                   jlong token,
                                                                   jint result,
                                                                   jstring input_text,
                                                                   jboolean checkbox_checked) {
  auto handler = nativeapi::TakeDialogCallback(static_cast<int64_t>(token));
  if (!handler) {
    return;
  }
  const std::string text =
      (env && input_text) ? nativeapi::android::FromJavaString(env, input_text) : std::string{};
  handler(static_cast<int>(result), text, checkbox_checked == JNI_TRUE);
}
