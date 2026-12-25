#pragma once
// Internal checked helpers for public ArkTS APIs. No values may escape their UI scope.
#include <napi/native_api.h>
#include <cstdint>
#include <string>
#include <vector>

namespace nativeapi::ohos::js {
inline void ClearException(napi_env env) {
  bool pending = false;
  if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
    napi_value error;
    napi_get_and_clear_last_exception(env, &error);
  }
}
inline bool Property(napi_env env, napi_value object, const char* name, napi_value& value) {
  if (!object || napi_get_named_property(env, object, name, &value) != napi_ok) {
    ClearException(env);
    value = nullptr;
    return false;
  }
  return true;
}
inline bool Call(napi_env env,
                 napi_value object,
                 const char* name,
                 const std::vector<napi_value>& args,
                 napi_value& result) {
  napi_value method;
  if (!Property(env, object, name, method) ||
      napi_call_function(env, object, method, args.size(), args.data(), &result) != napi_ok) {
    ClearException(env);
    result = nullptr;
    return false;
  }
  return true;
}
inline bool Module(napi_env env, const char* name, napi_value& value) {
  if (napi_load_module(env, name, &value) != napi_ok) {
    ClearException(env);
    value = nullptr;
    return false;
  }
  return true;
}
inline std::string String(napi_env env, napi_value value) {
  size_t length = 0;
  if (!value || napi_get_value_string_utf8(env, value, nullptr, 0, &length) != napi_ok)
    return {};
  std::string result(length + 1, '\0');
  if (napi_get_value_string_utf8(env, value, result.data(), result.size(), &length) != napi_ok)
    return {};
  result.resize(length);
  return result;
}
inline std::string StringProperty(napi_env env, napi_value object, const char* name) {
  napi_value value;
  return Property(env, object, name, value) ? String(env, value) : "";
}
inline napi_value Number(napi_env env, double number) {
  napi_value value = nullptr;
  napi_create_double(env, number, &value);
  return value;
}
inline napi_value CreateString(napi_env env, const std::string& text) {
  napi_value value = nullptr;
  if (napi_create_string_utf8(env, text.data(), text.size(), &value) != napi_ok) {
    ClearException(env);
    return nullptr;
  }
  return value;
}
inline bool Int32Property(napi_env env, napi_value object, const char* name, int32_t& out) {
  napi_value value = nullptr;
  if (!Property(env, object, name, value) || !value ||
      napi_get_value_int32(env, value, &out) != napi_ok) {
    ClearException(env);
    return false;
  }
  return true;
}
inline bool DoubleProperty(napi_env env, napi_value object, const char* name, double& out) {
  napi_value value = nullptr;
  if (!Property(env, object, name, value) || !value ||
      napi_get_value_double(env, value, &out) != napi_ok) {
    ClearException(env);
    return false;
  }
  return true;
}
inline bool BoolProperty(napi_env env, napi_value object, const char* name, bool& out) {
  napi_value value = nullptr;
  if (!Property(env, object, name, value) || !value ||
      napi_get_value_bool(env, value, &out) != napi_ok) {
    ClearException(env);
    return false;
  }
  return true;
}
inline bool IsPromise(napi_env env, napi_value value) {
  bool is_promise = false;
  if (!env || !value || napi_is_promise(env, value, &is_promise) != napi_ok) {
    if (env)
      ClearException(env);
    return false;
  }
  return is_promise;
}
inline bool ErrorCode(napi_env env, napi_value error, int32_t& out) {
  if (!env || !error)
    return false;
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, error, &type) != napi_ok) {
    ClearException(env);
    return false;
  }
  if (type == napi_number) {
    if (napi_get_value_int32(env, error, &out) != napi_ok) {
      ClearException(env);
      return false;
    }
    return true;
  }
  if (type == napi_object)
    return Int32Property(env, error, "code", out);
  return false;
}
inline std::string ErrorMessage(napi_env env, napi_value error) {
  if (!env || !error)
    return {};
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, error, &type) != napi_ok) {
    ClearException(env);
    return {};
  }
  if (type == napi_string)
    return String(env, error);
  if (type == napi_object)
    return StringProperty(env, error, "message");
  return {};
}
}  // namespace nativeapi::ohos::js
