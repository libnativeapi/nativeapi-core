#include "../../foundation/log.h"
#include "../../preferences.h"
#include "android_runtime.h"

#include <exception>

namespace nativeapi {
namespace {

constexpr jint kModePrivate = 0;

jmethodID GetMethod(JNIEnv* env, jobject object, const char* name, const char* signature) {
  if (!env || !object)
    return nullptr;
  jclass cls = env->GetObjectClass(object);
  if (android::ClearException(env) || !cls)
    return nullptr;
  jmethodID method = env->GetMethodID(cls, name, signature);
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !method)
    return nullptr;
  return method;
}

jobject GetSharedPreferences(JNIEnv* env, const std::string& scope) {
  jobject context = android::ApplicationContext();
  if (!env || !context)
    return nullptr;

  jmethodID get_prefs =
      GetMethod(env, context, "getSharedPreferences",
                "(Ljava/lang/String;I)Landroid/content/SharedPreferences;");
  if (!get_prefs)
    return nullptr;

  jstring prefs_name = android::ToJavaString(env, "nativeapi_prefs_" + scope);
  if (!prefs_name)
    return nullptr;

  jobject prefs = env->CallObjectMethod(context, get_prefs, prefs_name, kModePrivate);
  env->DeleteLocalRef(prefs_name);
  if (android::ClearException(env) || !prefs) {
    NATIVEAPI_LOG_WARN("Preferences", "Context.getSharedPreferences failed for scope '"
                                          << scope << "'");
    return nullptr;
  }
  return prefs;
}

jobject OpenEditor(JNIEnv* env, jobject prefs) {
  jmethodID edit_method =
      GetMethod(env, prefs, "edit", "()Landroid/content/SharedPreferences$Editor;");
  if (!edit_method)
    return nullptr;
  jobject editor = env->CallObjectMethod(prefs, edit_method);
  if (android::ClearException(env) || !editor)
    return nullptr;
  return editor;
}

bool ApplyEditor(JNIEnv* env, jobject editor) {
  jmethodID apply_method = GetMethod(env, editor, "apply", "()V");
  if (!apply_method)
    return false;
  env->CallVoidMethod(editor, apply_method);
  if (android::ClearException(env)) {
    NATIVEAPI_LOG_WARN("Preferences", "SharedPreferences.Editor.apply failed");
    return false;
  }
  return true;
}

bool ContainsKey(JNIEnv* env, jobject prefs, jstring jkey) {
  jmethodID contains_method = GetMethod(env, prefs, "contains", "(Ljava/lang/String;)Z");
  if (!contains_method)
    return false;
  const jboolean exists = env->CallBooleanMethod(prefs, contains_method, jkey);
  if (android::ClearException(env))
    return false;
  return exists == JNI_TRUE;
}

}  // namespace

class Preferences::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {}

  ~Impl() = default;

  bool Set(const std::string& key, const std::string& value) {
    try {
      android::Environment env_scope;
      if (!env_scope)
        return false;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return false;
      jobject editor = OpenEditor(env, prefs);
      if (!editor)
        return false;

      jmethodID put_string =
          GetMethod(env, editor, "putString",
                    "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/SharedPreferences$Editor;");
      if (!put_string)
        return false;

      jstring jkey = android::ToJavaString(env, key);
      jstring jval = android::ToJavaString(env, value);
      if (!jkey || !jval)
        return false;

      jobject returned = env->CallObjectMethod(editor, put_string, jkey, jval);
      if (returned)
        env->DeleteLocalRef(returned);
      if (android::ClearException(env)) {
        NATIVEAPI_LOG_WARN("Preferences", "SharedPreferences.Editor.putString failed");
        return false;
      }

      return ApplyEditor(env, editor);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "Set failed: " << e.what());
      return false;
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "Set failed with unknown exception");
      return false;
    }
  }

  std::optional<std::string> GetOptional(const std::string& key) const {
    try {
      android::Environment env_scope;
      if (!env_scope)
        return std::nullopt;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return std::nullopt;

      jstring jkey = android::ToJavaString(env, key);
      if (!jkey)
        return std::nullopt;

      if (!ContainsKey(env, prefs, jkey))
        return std::nullopt;

      jmethodID get_string =
          GetMethod(env, prefs, "getString",
                    "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
      if (!get_string)
        return std::nullopt;

      auto jval = static_cast<jstring>(env->CallObjectMethod(prefs, get_string, jkey, nullptr));
      if (android::ClearException(env) || !jval)
        return std::nullopt;

      return android::FromJavaString(env, jval);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "GetOptional failed: " << e.what());
      return std::nullopt;
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "GetOptional failed with unknown exception");
      return std::nullopt;
    }
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    auto value = GetOptional(key);
    return value.has_value() ? *value : default_value;
  }

  bool Remove(const std::string& key) {
    try {
      android::Environment env_scope;
      if (!env_scope)
        return false;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return false;

      jstring jkey = android::ToJavaString(env, key);
      if (!jkey)
        return false;

      if (!ContainsKey(env, prefs, jkey))
        return false;

      jobject editor = OpenEditor(env, prefs);
      if (!editor)
        return false;

      jmethodID remove_method =
          GetMethod(env, editor, "remove",
                    "(Ljava/lang/String;)Landroid/content/SharedPreferences$Editor;");
      if (!remove_method)
        return false;

      jobject returned = env->CallObjectMethod(editor, remove_method, jkey);
      if (returned)
        env->DeleteLocalRef(returned);
      if (android::ClearException(env)) {
        NATIVEAPI_LOG_WARN("Preferences", "SharedPreferences.Editor.remove failed");
        return false;
      }

      return ApplyEditor(env, editor);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "Remove failed: " << e.what());
      return false;
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "Remove failed with unknown exception");
      return false;
    }
  }

  bool Clear() {
    try {
      android::Environment env_scope;
      if (!env_scope)
        return false;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return false;

      jobject editor = OpenEditor(env, prefs);
      if (!editor)
        return false;

      jmethodID clear_method =
          GetMethod(env, editor, "clear", "()Landroid/content/SharedPreferences$Editor;");
      if (!clear_method)
        return false;

      jobject returned = env->CallObjectMethod(editor, clear_method);
      if (returned)
        env->DeleteLocalRef(returned);
      if (android::ClearException(env)) {
        NATIVEAPI_LOG_WARN("Preferences", "SharedPreferences.Editor.clear failed");
        return false;
      }

      return ApplyEditor(env, editor);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "Clear failed: " << e.what());
      return false;
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "Clear failed with unknown exception");
      return false;
    }
  }

  bool Contains(const std::string& key) const {
    try {
      android::Environment env_scope;
      if (!env_scope)
        return false;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return false;

      jstring jkey = android::ToJavaString(env, key);
      if (!jkey)
        return false;

      return ContainsKey(env, prefs, jkey);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "Contains failed: " << e.what());
      return false;
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "Contains failed with unknown exception");
      return false;
    }
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    auto all = GetAll();
    keys.reserve(all.size());
    for (const auto& entry : all) {
      keys.push_back(entry.first);
    }
    return keys;
  }

  size_t GetSize() const { return GetAll().size(); }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> result;
    try {
      android::Environment env_scope;
      if (!env_scope)
        return result;
      JNIEnv* env = env_scope.get();

      jobject prefs = GetSharedPreferences(env, scope_);
      if (!prefs)
        return result;

      jmethodID get_all = GetMethod(env, prefs, "getAll", "()Ljava/util/Map;");
      if (!get_all)
        return result;

      jobject map = env->CallObjectMethod(prefs, get_all);
      if (android::ClearException(env) || !map)
        return result;

      jmethodID entry_set_method = GetMethod(env, map, "entrySet", "()Ljava/util/Set;");
      if (!entry_set_method)
        return result;

      jobject entry_set = env->CallObjectMethod(map, entry_set_method);
      if (android::ClearException(env) || !entry_set)
        return result;

      jmethodID iterator_method = GetMethod(env, entry_set, "iterator", "()Ljava/util/Iterator;");
      if (!iterator_method)
        return result;

      jobject iterator = env->CallObjectMethod(entry_set, iterator_method);
      if (android::ClearException(env) || !iterator)
        return result;

      jmethodID has_next = GetMethod(env, iterator, "hasNext", "()Z");
      jmethodID next = GetMethod(env, iterator, "next", "()Ljava/lang/Object;");
      jclass entry_cls = env->FindClass("java/util/Map$Entry");
      jclass string_cls = env->FindClass("java/lang/String");
      if (android::ClearException(env) || !has_next || !next || !entry_cls || !string_cls)
        return result;

      jmethodID get_key = env->GetMethodID(entry_cls, "getKey", "()Ljava/lang/Object;");
      jmethodID get_value = env->GetMethodID(entry_cls, "getValue", "()Ljava/lang/Object;");
      if (android::ClearException(env) || !get_key || !get_value)
        return result;

      while (env->CallBooleanMethod(iterator, has_next) == JNI_TRUE) {
        if (android::ClearException(env))
          break;
        jobject entry = env->CallObjectMethod(iterator, next);
        if (android::ClearException(env) || !entry)
          break;

        jobject key_obj = env->CallObjectMethod(entry, get_key);
        jobject value_obj = env->CallObjectMethod(entry, get_value);
        const bool had_exception = android::ClearException(env);

        if (!had_exception && key_obj && value_obj &&
            env->IsInstanceOf(key_obj, string_cls) == JNI_TRUE &&
            env->IsInstanceOf(value_obj, string_cls) == JNI_TRUE) {
          try {
            result.emplace(android::FromJavaString(env, static_cast<jstring>(key_obj)),
                           android::FromJavaString(env, static_cast<jstring>(value_obj)));
          } catch (const std::exception& e) {
            NATIVEAPI_LOG_WARN("Preferences", "Skipping entry with invalid UTF-16: " << e.what());
          }
        }

        if (key_obj)
          env->DeleteLocalRef(key_obj);
        if (value_obj)
          env->DeleteLocalRef(value_obj);
        env->DeleteLocalRef(entry);
      }
      android::ClearException(env);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("Preferences", "GetAll failed: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("Preferences", "GetAll failed with unknown exception");
    }
    return result;
  }

  const std::string& GetScope() const { return scope_; }

 private:
  std::string scope_;
};

bool Preferences::IsSupported() {
  return android::ApplicationContext() != nullptr;
}

Preferences::Preferences() : Preferences("default") {}

Preferences::Preferences(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

Preferences::~Preferences() = default;

bool Preferences::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

std::string Preferences::Get(const std::string& key, const std::string& default_value) const {
  return pimpl_->Get(key, default_value);
}

std::optional<std::string> Preferences::GetOptional(const std::string& key) const {
  return pimpl_->GetOptional(key);
}

bool Preferences::Remove(const std::string& key) {
  return pimpl_->Remove(key);
}

bool Preferences::Clear() {
  return pimpl_->Clear();
}

bool Preferences::Contains(const std::string& key) const {
  return pimpl_->Contains(key);
}

std::vector<std::string> Preferences::GetKeys() const {
  return pimpl_->GetKeys();
}

size_t Preferences::GetSize() const {
  return pimpl_->GetSize();
}

std::map<std::string, std::string> Preferences::GetAll() const {
  return pimpl_->GetAll();
}

std::string Preferences::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
