#include "../../clipboard_impl.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace nativeapi {
namespace {
constexpr unsigned Bit(ClipboardReadFormat format) {
  return 1u << static_cast<unsigned>(format);
}
constexpr const char* kExtraIsSensitiveFallback = "android.content.extra.IS_SENSITIVE";
constexpr const char* kClipboardCacheSubdir = "nativeapi_clipboard";
constexpr const char* kFileProviderAuthoritySuffix = ".nativeapi.fileprovider";
constexpr size_t kMaxRetainedTempImages = 8;

jclass Class(JNIEnv* env, const char* name) {
  auto value = env->FindClass(name);
  if (android::ClearException(env) || !value)
    throw std::runtime_error("Android clipboard class unavailable");
  return value;
}
jmethodID Method(JNIEnv* env, jobject object, const char* name, const char* signature) {
  auto cls = env->GetObjectClass(object);
  auto method = cls ? env->GetMethodID(cls, name, signature) : nullptr;
  if (cls)
    env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !method)
    throw std::runtime_error("Android clipboard method unavailable");
  return method;
}
void Check(JNIEnv* env) {
  if (android::ClearException(env))
    throw std::runtime_error("Android clipboard access failed");
}
jobject Board(JNIEnv* env) {
  auto context = android::ApplicationContext();
  if (!context)
    throw std::runtime_error("Android context unavailable");
  auto method = Method(env, context, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  auto service = android::ToJavaString(env, "clipboard");
  if (!service)
    throw std::runtime_error("Android clipboard service string allocation failed");
  auto board = env->CallObjectMethod(context, method, service);
  env->DeleteLocalRef(service);
  Check(env);
  if (!board)
    throw std::runtime_error("Android clipboard unavailable");
  return board;
}
std::string String(JNIEnv* env, jobject object) {
  if (!object)
    throw std::runtime_error("Android clipboard conversion failed");
  auto value = static_cast<jstring>(
      env->CallObjectMethod(object, Method(env, object, "toString", "()Ljava/lang/String;")));
  Check(env);
  if (!value)
    throw std::runtime_error("Android clipboard conversion failed");
  auto result = android::FromJavaString(env, value);
  env->DeleteLocalRef(value);
  return result;
}
int ApiLevel(JNIEnv* env) {
  auto cls = Class(env, "android/os/Build$VERSION");
  auto field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  if (android::ClearException(env) || !field) {
    env->DeleteLocalRef(cls);
    throw std::runtime_error("Android API level unavailable");
  }
  auto level = env->GetStaticIntField(cls, field);
  env->DeleteLocalRef(cls);
  Check(env);
  return level;
}
// Zero-toast metadata lookup: NEVER calls getPrimaryClip().
jobject PrimaryClipDescription(JNIEnv* env, jobject board) {
  auto description = env->CallObjectMethod(board, Method(env, board, "getPrimaryClipDescription",
                                                         "()Landroid/content/ClipDescription;"));
  Check(env);
  return description;
}
bool DescriptionHasMimeType(JNIEnv* env, jobject description, const char* mime_type) {
  if (!description || !mime_type)
    return false;
  auto mime = android::ToJavaString(env, mime_type);
  if (!mime)
    return false;
  const jboolean has = env->CallBooleanMethod(
      description, Method(env, description, "hasMimeType", "(Ljava/lang/String;)Z"), mime);
  env->DeleteLocalRef(mime);
  Check(env);
  return has == JNI_TRUE;
}
jstring ExtraIsSensitiveKey(JNIEnv* env) {
  if (ApiLevel(env) >= 33) {
    auto cls = env->FindClass("android/content/ClipDescription");
    if (!android::ClearException(env) && cls) {
      auto field = env->GetStaticFieldID(cls, "EXTRA_IS_SENSITIVE", "Ljava/lang/String;");
      if (!android::ClearException(env) && field) {
        auto key = static_cast<jstring>(env->GetStaticObjectField(cls, field));
        if (!android::ClearException(env) && key) {
          env->DeleteLocalRef(cls);
          return key;
        }
      }
      env->DeleteLocalRef(cls);
    }
  }
  return android::ToJavaString(env, kExtraIsSensitiveFallback);
}
bool IsDescriptionConcealed(JNIEnv* env, jobject description) {
  if (!description || ApiLevel(env) < 24)
    return false;
  auto extras = env->CallObjectMethod(
      description, Method(env, description, "getExtras", "()Landroid/os/PersistableBundle;"));
  Check(env);
  if (!extras)
    return false;
  auto key = ExtraIsSensitiveKey(env);
  if (!key) {
    env->DeleteLocalRef(extras);
    return false;
  }
  const jboolean sensitive = env->CallBooleanMethod(
      extras, Method(env, extras, "getBoolean", "(Ljava/lang/String;Z)Z"), key, JNI_FALSE);
  env->DeleteLocalRef(key);
  env->DeleteLocalRef(extras);
  Check(env);
  return sensitive == JNI_TRUE;
}
void MarkDescriptionConcealed(JNIEnv* env, jobject description) {
  if (!description || ApiLevel(env) < 24)
    return;
  auto extras = env->CallObjectMethod(
      description, Method(env, description, "getExtras", "()Landroid/os/PersistableBundle;"));
  Check(env);
  if (!extras) {
    auto bundle_cls = Class(env, "android/os/PersistableBundle");
    auto ctor = env->GetMethodID(bundle_cls, "<init>", "()V");
    if (android::ClearException(env) || !ctor) {
      env->DeleteLocalRef(bundle_cls);
      throw std::runtime_error("PersistableBundle constructor unavailable");
    }
    extras = env->NewObject(bundle_cls, ctor);
    env->DeleteLocalRef(bundle_cls);
    Check(env);
    if (!extras)
      throw std::runtime_error("Failed to allocate PersistableBundle");
  }
  auto key = ExtraIsSensitiveKey(env);
  if (!key) {
    env->DeleteLocalRef(extras);
    throw std::runtime_error("Failed to allocate EXTRA_IS_SENSITIVE key");
  }
  env->CallVoidMethod(extras, Method(env, extras, "putBoolean", "(Ljava/lang/String;Z)V"), key,
                      JNI_TRUE);
  env->DeleteLocalRef(key);
  Check(env);
  env->CallVoidMethod(
      description, Method(env, description, "setExtras", "(Landroid/os/PersistableBundle;)V"),
      extras);
  env->DeleteLocalRef(extras);
  Check(env);
}
bool ReadDescriptionTimestamp(JNIEnv* env, jobject board, bool& has_clip, int64_t& timestamp) {
  if (ApiLevel(env) < 26)
    return false;
  auto description = PrimaryClipDescription(env, board);
  if (!description) {
    has_clip = false;
    timestamp = 0;
    return true;
  }
  const jlong ts =
      env->CallLongMethod(description, Method(env, description, "getTimestamp", "()J"));
  env->DeleteLocalRef(description);
  Check(env);
  has_clip = true;
  timestamp = static_cast<int64_t>(ts);
  return true;
}
std::string Stamp(JNIEnv* env, jobject board) {
  auto description = PrimaryClipDescription(env, board);
  if (!description)
    return "empty";
  std::string result;
  if (ApiLevel(env) >= 26) {
    auto timestamp =
        env->CallLongMethod(description, Method(env, description, "getTimestamp", "()J"));
    Check(env);
    result = std::to_string(timestamp);
  } else {
    // Older releases lack metadata revisions and do not impose Android 10's
    // clipboard access restrictions. Inspect only while the host has focus.
    auto clip = env->CallObjectMethod(
        board, Method(env, board, "getPrimaryClip", "()Landroid/content/ClipData;"));
    Check(env);
    result = clip ? String(env, clip) : "empty";
    if (clip)
      env->DeleteLocalRef(clip);
  }
  env->DeleteLocalRef(description);
  return result;
}
std::shared_ptr<Image> ReadImage(JNIEnv* env, jobject resolver, jobject uri) {
  auto stream = env->CallObjectMethod(
      resolver,
      Method(env, resolver, "openInputStream", "(Landroid/net/Uri;)Ljava/io/InputStream;"), uri);
  Check(env);
  if (!stream)
    throw std::runtime_error("Android image stream unavailable");
  std::vector<unsigned char> bytes;
  try {
    auto buffer = env->NewByteArray(8192);
    Check(env);
    if (!buffer)
      throw std::runtime_error("Android image buffer unavailable");
    auto read = Method(env, stream, "read", "([B)I");
    while (true) {
      int count = env->CallIntMethod(stream, read, buffer);
      Check(env);
      if (count < 0)
        break;
      if (count == 0)
        continue;
      const auto offset = bytes.size();
      bytes.resize(offset + count);
      env->GetByteArrayRegion(buffer, 0, count, reinterpret_cast<jbyte*>(bytes.data() + offset));
      Check(env);
    }
    env->DeleteLocalRef(buffer);
  } catch (...) {
    env->CallVoidMethod(stream, Method(env, stream, "close", "()V"));
    android::ClearException(env);
    env->DeleteLocalRef(stream);
    throw;
  }
  env->CallVoidMethod(stream, Method(env, stream, "close", "()V"));
  Check(env);
  env->DeleteLocalRef(stream);
  auto image = Image::FromBase64(clipboard_internal::Base64(bytes.data(), bytes.size()));
  if (!image)
    throw std::runtime_error("Android image conversion failed");
  return image;
}
void PruneTempClipboardImages(const std::filesystem::path& cache_dir) {
  std::error_code ec;
  std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> entries;
  for (const auto& entry : std::filesystem::directory_iterator(cache_dir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    const auto name = entry.path().filename().string();
    if (name.rfind("clipboard_", 0) == 0 && name.size() > 4 &&
        name.compare(name.size() - 4, 4, ".png") == 0) {
      auto mtime = entry.last_write_time(ec);
      if (!ec)
        entries.emplace_back(mtime, entry.path());
    }
  }
  if (entries.size() <= kMaxRetainedTempImages)
    return;
  std::sort(entries.begin(), entries.end(),
            [](const auto& a, const auto& b) { return a.first > b.first; });
  for (size_t i = kMaxRetainedTempImages; i < entries.size(); ++i) {
    std::filesystem::remove(entries[i].second, ec);
  }
}
jclass LoadClassFromContext(JNIEnv* env, jobject context, const char* binary_name) {
  if (!env || !context || !binary_name)
    return nullptr;
  jobject loader = env->CallObjectMethod(
      context, Method(env, context, "getClassLoader", "()Ljava/lang/ClassLoader;"));
  if (android::ClearException(env) || !loader)
    return nullptr;
  jmethodID load_class = nullptr;
  jclass loader_cls = env->GetObjectClass(loader);
  if (!android::ClearException(env) && loader_cls) {
    load_class =
        env->GetMethodID(loader_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    env->DeleteLocalRef(loader_cls);
  }
  if (android::ClearException(env) || !load_class) {
    env->DeleteLocalRef(loader);
    return nullptr;
  }
  jstring name_str = android::ToJavaString(env, binary_name);
  jclass loaded = name_str
                      ? static_cast<jclass>(env->CallObjectMethod(loader, load_class, name_str))
                      : nullptr;
  if (name_str)
    env->DeleteLocalRef(name_str);
  env->DeleteLocalRef(loader);
  if (android::ClearException(env) || !loaded)
    return nullptr;
  return loaded;
}
jclass FindFileProviderClass(JNIEnv* env, jobject context) {
  if (jclass cls = LoadClassFromContext(env, context, "androidx.core.content.FileProvider"))
    return cls;
  if (jclass cls = LoadClassFromContext(env, context, "android.support.v4.content.FileProvider"))
    return cls;
  jclass cls = env->FindClass("androidx/core/content/FileProvider");
  if (!android::ClearException(env) && cls)
    return cls;
  cls = env->FindClass("android/support/v4/content/FileProvider");
  if (!android::ClearException(env) && cls)
    return cls;
  return nullptr;
}
jobject CreateImageContentUri(JNIEnv* env,
                              const std::vector<unsigned char>& png_bytes,
                              std::filesystem::path& created_file) {
  auto context = android::ApplicationContext();
  if (!context)
    return nullptr;

  auto cache_dir_obj =
      env->CallObjectMethod(context, Method(env, context, "getCacheDir", "()Ljava/io/File;"));
  Check(env);
  if (!cache_dir_obj)
    return nullptr;
  auto cache_path_jstr = static_cast<jstring>(env->CallObjectMethod(
      cache_dir_obj, Method(env, cache_dir_obj, "getAbsolutePath", "()Ljava/lang/String;")));
  env->DeleteLocalRef(cache_dir_obj);
  Check(env);
  if (!cache_path_jstr)
    return nullptr;
  const std::string cache_path = android::FromJavaString(env, cache_path_jstr);
  env->DeleteLocalRef(cache_path_jstr);
  if (cache_path.empty())
    return nullptr;

  auto pkg_jstr = static_cast<jstring>(env->CallObjectMethod(
      context, Method(env, context, "getPackageName", "()Ljava/lang/String;")));
  Check(env);
  if (!pkg_jstr)
    return nullptr;
  const std::string package_name = android::FromJavaString(env, pkg_jstr);
  env->DeleteLocalRef(pkg_jstr);
  if (package_name.empty())
    return nullptr;

  jclass provider_cls = FindFileProviderClass(env, context);
  if (!provider_cls) {
    NATIVEAPI_LOG_ERROR("Clipboard",
                        "Android image write requires FileProvider (androidx.core.content."
                        "FileProvider) with authority '"
                            << package_name << kFileProviderAuthoritySuffix << "'");
    return nullptr;
  }
  auto get_uri_for_file = env->GetStaticMethodID(
      provider_cls, "getUriForFile",
      "(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;");
  if (android::ClearException(env) || !get_uri_for_file) {
    env->DeleteLocalRef(provider_cls);
    NATIVEAPI_LOG_ERROR("Clipboard", "FileProvider.getUriForFile method unavailable");
    return nullptr;
  }

  std::error_code ec;
  const std::filesystem::path dir = std::filesystem::u8path(cache_path) / kClipboardCacheSubdir;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    env->DeleteLocalRef(provider_cls);
    NATIVEAPI_LOG_ERROR("Clipboard",
                        "Failed to create clipboard cache dir: " << ec.message());
    return nullptr;
  }

  static std::atomic<uint64_t> counter{0};
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed) + 1;
  const std::filesystem::path file_path =
      dir / ("clipboard_" + std::to_string(now_ms) + "_" + std::to_string(seq) + ".png");

  {
    std::ofstream out(file_path, std::ios::binary | std::ios::trunc);
    if (!out) {
      env->DeleteLocalRef(provider_cls);
      NATIVEAPI_LOG_ERROR("Clipboard", "Failed to open temporary clipboard PNG file");
      return nullptr;
    }
    out.write(reinterpret_cast<const char*>(png_bytes.data()),
              static_cast<std::streamsize>(png_bytes.size()));
    out.flush();
    if (!out.good()) {
      out.close();
      std::filesystem::remove(file_path, ec);
      env->DeleteLocalRef(provider_cls);
      NATIVEAPI_LOG_ERROR("Clipboard", "Failed to write temporary clipboard PNG file");
      return nullptr;
    }
  }
  created_file = file_path;

  auto file_cls = Class(env, "java/io/File");
  auto file_ctor = env->GetMethodID(file_cls, "<init>", "(Ljava/lang/String;)V");
  if (android::ClearException(env) || !file_ctor) {
    env->DeleteLocalRef(file_cls);
    env->DeleteLocalRef(provider_cls);
    return nullptr;
  }
  auto path_jstr = android::ToJavaString(env, file_path.u8string());
  auto java_file = path_jstr ? env->NewObject(file_cls, file_ctor, path_jstr) : nullptr;
  if (path_jstr)
    env->DeleteLocalRef(path_jstr);
  env->DeleteLocalRef(file_cls);
  if (android::ClearException(env) || !java_file) {
    env->DeleteLocalRef(provider_cls);
    return nullptr;
  }

  const std::string authority = package_name + kFileProviderAuthoritySuffix;
  auto authority_jstr = android::ToJavaString(env, authority);
  jobject uri = authority_jstr ? env->CallStaticObjectMethod(provider_cls, get_uri_for_file,
                                                             context, authority_jstr, java_file)
                               : nullptr;
  if (authority_jstr)
    env->DeleteLocalRef(authority_jstr);
  env->DeleteLocalRef(java_file);
  env->DeleteLocalRef(provider_cls);
  if (android::ClearException(env) || !uri) {
    NATIVEAPI_LOG_ERROR("Clipboard",
                        "FileProvider.getUriForFile failed for authority '"
                            << authority
                            << "'; verify AndroidManifest.xml and cache-path '"
                            << kClipboardCacheSubdir << "/'");
    return nullptr;
  }

  PruneTempClipboardImages(dir);
  return uri;
}
ClipboardData Snapshot(JNIEnv* env, jobject board, unsigned mask) {
  const auto before = Stamp(env, board);
  ClipboardData data;
  auto description = PrimaryClipDescription(env, board);
  if (description) {
    data.is_concealed = IsDescriptionConcealed(env, description);
    env->DeleteLocalRef(description);
  }
  auto clip = env->CallObjectMethod(
      board, Method(env, board, "getPrimaryClip", "()Landroid/content/ClipData;"));
  Check(env);
  if (clip) {
    int count = env->CallIntMethod(clip, Method(env, clip, "getItemCount", "()I"));
    Check(env);
    auto item_at = Method(env, clip, "getItemAt", "(I)Landroid/content/ClipData$Item;");
    auto context = android::ApplicationContext();
    auto resolver = env->CallObjectMethod(context,
                                          Method(env, context, "getContentResolver",
                                                 "()Landroid/content/ContentResolver;"));
    Check(env);
    for (int i = 0; i < count; ++i) {
      auto item = env->CallObjectMethod(clip, item_at, i);
      Check(env);
      if (!item)
        throw std::runtime_error("Android clipboard item unavailable");
      if (mask & Bit(ClipboardReadFormat::Text)) {
        auto text =
            env->CallObjectMethod(item, Method(env, item, "getText", "()Ljava/lang/CharSequence;"));
        Check(env);
        if (text && !data.text)
          data.text = String(env, text);
        if (text)
          env->DeleteLocalRef(text);
      }
      if (mask & Bit(ClipboardReadFormat::Html)) {
        auto html = static_cast<jstring>(
            env->CallObjectMethod(item, Method(env, item, "getHtmlText", "()Ljava/lang/String;")));
        Check(env);
        if (html && !data.html)
          data.html = android::FromJavaString(env, html);
        if (html)
          env->DeleteLocalRef(html);
      }
      if (mask & (Bit(ClipboardReadFormat::Image) | Bit(ClipboardReadFormat::FilePaths))) {
        auto uri = env->CallObjectMethod(item, Method(env, item, "getUri", "()Landroid/net/Uri;"));
        Check(env);
        if (uri) {
          if ((mask & Bit(ClipboardReadFormat::Image)) && !data.image) {
            auto type = static_cast<jstring>(env->CallObjectMethod(
                resolver, Method(env, resolver, "getType", "(Landroid/net/Uri;)Ljava/lang/String;"),
                uri));
            Check(env);
            if (type && android::FromJavaString(env, type).find("image/") == 0)
              data.image = ReadImage(env, resolver, uri);
            if (type)
              env->DeleteLocalRef(type);
          }
          if (mask & Bit(ClipboardReadFormat::FilePaths)) {
            auto scheme =
                env->CallObjectMethod(uri, Method(env, uri, "getScheme", "()Ljava/lang/String;"));
            auto host =
                env->CallObjectMethod(uri, Method(env, uri, "getHost", "()Ljava/lang/String;"));
            Check(env);
            if (scheme && String(env, scheme) == "file" &&
                (!host || String(env, host).empty() || String(env, host) == "localhost")) {
              auto path =
                  env->CallObjectMethod(uri, Method(env, uri, "getPath", "()Ljava/lang/String;"));
              Check(env);
              data.file_paths.push_back(String(env, path));
              env->DeleteLocalRef(path);
            }
            if (scheme)
              env->DeleteLocalRef(scheme);
            if (host)
              env->DeleteLocalRef(host);
          }
          env->DeleteLocalRef(uri);
        }
      }
      env->DeleteLocalRef(item);
    }
    if (resolver)
      env->DeleteLocalRef(resolver);
    env->DeleteLocalRef(clip);
  }
  if (before != Stamp(env, board) || !clipboard_internal::ValidData(data))
    throw std::runtime_error("Android clipboard snapshot changed or is invalid");
  return data;
}
}  // namespace

struct Clipboard::Impl::Platform {
  std::optional<std::string> revision;
  clipboard_internal::TimestampChangeTracker change_tracker;
};
Clipboard::Impl::Impl(Clipboard* owner) : owner(owner), platform(std::make_unique<Platform>()) {}
Clipboard::Impl::~Impl() {
  Stop();
}
bool Clipboard::IsSupported() {
  return android::IsInitialized();
}
bool Clipboard::IsChangeMonitoringSupported() {
  return IsSupported();
}
void Clipboard::Impl::Read(unsigned mask, std::function<void(bool, ClipboardData)> callback) {
  auto complete = std::make_shared<std::function<void(bool, ClipboardData)>>(std::move(callback));
  if (!android::Post([mask, complete] {
        bool ok = false;
        ClipboardData data;
        try {
          android::Environment scope;
          if (scope && android::IsActive()) {
            data = Snapshot(scope.get(), Board(scope.get()), mask);
            ok = true;
          }
        } catch (const std::exception& e) {
          NATIVEAPI_LOG_ERROR("Clipboard", "Read failed: " << e.what());
        } catch (...) {
          NATIVEAPI_LOG_ERROR("Clipboard", "Read failed with unknown exception");
        }
        (*complete)(ok, ok ? std::move(data) : ClipboardData{});
      }))
    (*complete)(false, {});
}
bool Clipboard::Impl::Write(const ClipboardData& data) {
  // File path cross-application publication and RTF writes are unsupported on Android;
  // HTML-only writes require an explicit plain-text fallback on Android ClipData.
  if (data.rtf || !data.file_paths.empty() || (data.html && !data.text))
    return false;

  std::vector<unsigned char> png_bytes;
  if (data.image) {
    png_bytes = clipboard_internal::DecodeBase64(data.image->ToBase64());
    if (png_bytes.empty())
      return false;
  }

  bool result = false;
  android::RunSync([&] {
    std::filesystem::path created_temp_file;
    try {
      android::Environment scope;
      if (!scope || !android::IsActive())
        return;
      auto* env = scope.get();
      auto board = Board(env);
      if (!data.text && !data.image) {
        if (ApiLevel(env) < 28)
          return;
        env->CallVoidMethod(board, Method(env, board, "clearPrimaryClip", "()V"));
        Check(env);
        if (ApiLevel(env) >= 26)
          platform->change_tracker.RecordLocalChange(false, 0);
        result = true;
        return;
      }

      auto clip_cls = Class(env, "android/content/ClipData");
      auto label = android::ToJavaString(env, "nativeapi");
      if (!label)
        return;

      jobject clip = nullptr;
      if (data.image) {
        jobject uri = CreateImageContentUri(env, png_bytes, created_temp_file);
        if (!uri)
          return;
        if (!data.text) {
          auto app_context = android::ApplicationContext();
          auto resolver = env->CallObjectMethod(
              app_context,
              Method(env, app_context, "getContentResolver",
                     "()Landroid/content/ContentResolver;"));
          Check(env);
          auto new_uri = env->GetStaticMethodID(
              clip_cls, "newUri",
              "(Landroid/content/ContentResolver;Ljava/lang/CharSequence;Landroid/net/Uri;)"
              "Landroid/content/ClipData;");
          Check(env);
          if (!resolver || !new_uri)
            return;
          clip = env->CallStaticObjectMethod(clip_cls, new_uri, resolver, label, uri);
          Check(env);
        } else {
          // Combined image + text/HTML payload: build a ClipDescription declaring all
          // advertised MIME types and a ClipData.Item carrying text, optional HTML, and URI.
          std::vector<const char*> mimes = {"image/png", "text/plain"};
          if (data.html)
            mimes.push_back("text/html");
          auto string_cls = Class(env, "java/lang/String");
          auto mime_array =
              env->NewObjectArray(static_cast<jsize>(mimes.size()), string_cls, nullptr);
          Check(env);
          for (size_t i = 0; i < mimes.size(); ++i) {
            auto entry = android::ToJavaString(env, mimes[i]);
            if (!entry)
              return;
            env->SetObjectArrayElement(mime_array, static_cast<jsize>(i), entry);
            env->DeleteLocalRef(entry);
            Check(env);
          }
          auto desc_cls = Class(env, "android/content/ClipDescription");
          auto desc_ctor =
              env->GetMethodID(desc_cls, "<init>", "(Ljava/lang/CharSequence;[Ljava/lang/String;)V");
          Check(env);
          auto desc = env->NewObject(desc_cls, desc_ctor, label, mime_array);
          Check(env);

          auto item_cls = Class(env, "android/content/ClipData$Item");
          auto item_ctor = env->GetMethodID(
              item_cls, "<init>",
              "(Ljava/lang/CharSequence;Ljava/lang/String;Landroid/content/Intent;"
              "Landroid/net/Uri;)V");
          Check(env);
          auto text = android::ToJavaString(env, *data.text);
          if (!text)
            return;
          jstring html = nullptr;
          if (data.html) {
            html = android::ToJavaString(env, *data.html);
            if (!html)
              return;
          }
          auto item = env->NewObject(item_cls, item_ctor, text, html, nullptr, uri);
          Check(env);

          auto clip_ctor = env->GetMethodID(
              clip_cls, "<init>",
              "(Landroid/content/ClipDescription;Landroid/content/ClipData$Item;)V");
          Check(env);
          clip = env->NewObject(clip_cls, clip_ctor, desc, item);
          Check(env);
        }
      } else {
        auto method = env->GetStaticMethodID(
            clip_cls, data.html ? "newHtmlText" : "newPlainText",
            data.html
                ? "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;Ljava/lang/String;)Landroid/"
                  "content/ClipData;"
                : "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;");
        Check(env);
        if (!method) {
          NATIVEAPI_LOG_ERROR("Clipboard", "ClipData factory method not found");
          return;
        }
        auto text = android::ToJavaString(env, *data.text);
        if (!text)
          return;
        if (data.html) {
          auto html = android::ToJavaString(env, *data.html);
          if (!html)
            return;
          clip = env->CallStaticObjectMethod(clip_cls, method, label, text, html);
        } else {
          clip = env->CallStaticObjectMethod(clip_cls, method, label, text);
        }
        Check(env);
      }

      if (!clip) {
        NATIVEAPI_LOG_ERROR("Clipboard", "ClipData creation returned null");
        return;
      }

      if (data.is_concealed) {
        auto desc = env->CallObjectMethod(
            clip, Method(env, clip, "getDescription", "()Landroid/content/ClipDescription;"));
        Check(env);
        if (desc) {
          MarkDescriptionConcealed(env, desc);
          env->DeleteLocalRef(desc);
        }
      }

      env->CallVoidMethod(
          board, Method(env, board, "setPrimaryClip", "(Landroid/content/ClipData;)V"), clip);
      Check(env);

      bool has_clip = true;
      int64_t timestamp = 0;
      if (ReadDescriptionTimestamp(env, board, has_clip, timestamp))
        platform->change_tracker.RecordLocalChange(has_clip, timestamp);
      result = true;
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Write failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Write failed with unknown exception");
    }
    if (!result && !created_temp_file.empty()) {
      std::error_code ec;
      std::filesystem::remove(created_temp_file, ec);
    }
  });
  return result;
}
void Clipboard::Impl::ReadCustomFormatBase64(
    const std::string&,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    callback(false, std::nullopt);
}
bool Clipboard::Impl::WriteCustomFormatBase64(const std::string&, const std::string&) {
  return false;
}
int64_t Clipboard::Impl::GetChangeCount() const {
  int64_t count = 0;
  android::RunSync([&] {
    try {
      android::Environment scope;
      if (!scope)
        return;
      auto* env = scope.get();
      bool has_clip = false;
      int64_t timestamp = 0;
      if (ReadDescriptionTimestamp(env, Board(env), has_clip, timestamp))
        count = platform->change_tracker.Observe(has_clip, timestamp);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Clipboard", "GetChangeCount failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("Clipboard", "GetChangeCount failed with unknown exception");
    }
  });
  return count;
}
bool Clipboard::Impl::IsConcealed() const {
  bool concealed = false;
  android::RunSync([&] {
    try {
      android::Environment scope;
      if (!scope)
        return;
      auto* env = scope.get();
      auto description = PrimaryClipDescription(env, Board(env));
      if (description) {
        concealed = IsDescriptionConcealed(env, description);
        env->DeleteLocalRef(description);
      }
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Clipboard", "IsConcealed failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("Clipboard", "IsConcealed failed with unknown exception");
    }
  });
  return concealed;
}
bool Clipboard::Impl::HasFormat(ClipboardReadFormat format) const {
  bool found = false;
  android::RunSync([&] {
    try {
      android::Environment scope;
      if (!scope)
        return;
      auto* env = scope.get();
      auto description = PrimaryClipDescription(env, Board(env));
      if (!description)
        return;
      switch (format) {
        case ClipboardReadFormat::Text:
          found = DescriptionHasMimeType(env, description, "text/plain") ||
                  DescriptionHasMimeType(env, description, "text/html");
          break;
        case ClipboardReadFormat::Html:
          found = DescriptionHasMimeType(env, description, "text/html");
          break;
        case ClipboardReadFormat::Rtf:
          found = DescriptionHasMimeType(env, description, "text/rtf") ||
                  DescriptionHasMimeType(env, description, "application/rtf");
          break;
        case ClipboardReadFormat::Image:
          found = DescriptionHasMimeType(env, description, "image/*");
          break;
        case ClipboardReadFormat::FilePaths:
          found = DescriptionHasMimeType(env, description, "text/uri-list");
          break;
        default:
          found = false;
          break;
      }
      env->DeleteLocalRef(description);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Clipboard", "HasFormat failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("Clipboard", "HasFormat failed with unknown exception");
    }
  });
  return found;
}
bool Clipboard::Impl::HasCustomFormat(const std::string& format) const {
  bool found = false;
  android::RunSync([&] {
    try {
      android::Environment scope;
      if (!scope)
        return;
      auto* env = scope.get();
      auto description = PrimaryClipDescription(env, Board(env));
      if (description) {
        found = DescriptionHasMimeType(env, description, format.c_str());
        env->DeleteLocalRef(description);
      }
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Clipboard", "HasCustomFormat failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("Clipboard", "HasCustomFormat failed with unknown exception");
    }
  });
  return found;
}
bool Clipboard::Impl::Start() {
  bool result = false;
  android::RunSync([&] {
    platform->revision.reset();
    auto sample = [this](bool notify) {
      if (!android::IsActive())
        return;
      try {
        android::Environment scope;
        if (!scope)
          return;
        auto* env = scope.get();
        auto board = Board(env);
        bool has_clip = false;
        int64_t timestamp = 0;
        if (ReadDescriptionTimestamp(env, board, has_clip, timestamp))
          platform->change_tracker.Observe(has_clip, timestamp);
        const auto current = Stamp(env, board);
        const bool changed = platform->revision && *platform->revision != current;
        platform->revision = current;
        if (notify && changed)
          Changed();
      } catch (const std::exception& e) {
        NATIVEAPI_LOG_WARN("Clipboard", "Change polling failed: " << e.what());
      } catch (...) {
        NATIVEAPI_LOG_WARN("Clipboard", "Change polling failed with unknown exception");
      }
    };
    sample(false);
    result = android::SetClipboardPoll([sample] { sample(true); });
  });
  return result;
}
void Clipboard::Impl::Stop() {
  android::RunSync([&] {
    android::SetClipboardPoll({});
    platform->revision.reset();
  });
  monitoring = false;
}

#include "../shared/stubs/clipboard_scope_stub.inl"
}  // namespace nativeapi
