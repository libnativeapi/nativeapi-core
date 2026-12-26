#include <shlobj.h>
#include <windows.h>
#include <fstream>
#include <sstream>
#include "../../foundation/log.h"
#include "../../preferences.h"

namespace nativeapi {

class Preferences::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {
    // Create registry key path
    registry_path_ = "Software\\NativeAPI\\Preferences\\" + scope;
  }

  ~Impl() = default;

  bool Set(const std::string& key, const std::string& value) {
    HKEY hkey;
    LONG result = RegCreateKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, NULL,
                                  REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hkey, NULL);

    if (result != ERROR_SUCCESS) {
      NATIVEAPI_LOG_WARN("Preferences", "RegCreateKeyExA failed, error=" << result);
      return false;
    }

    result =
        RegSetValueExA(hkey, key.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>(value.length() + 1));

    RegCloseKey(hkey);
    if (result != ERROR_SUCCESS) {
      NATIVEAPI_LOG_WARN("Preferences", "RegSetValueExA failed, error=" << result);
      return false;
    }
    return true;
  }

  std::optional<std::string> GetOptional(const std::string& key) const {
    HKEY hkey;
    LONG result = RegOpenKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, KEY_READ, &hkey);

    if (result != ERROR_SUCCESS) {
      return std::nullopt;
    }

    DWORD type = 0;
    DWORD buffer_size = 0;
    result = RegQueryValueExA(hkey, key.c_str(), NULL, &type, NULL, &buffer_size);
    if (result != ERROR_SUCCESS || type != REG_SZ) {
      RegCloseKey(hkey);
      return std::nullopt;
    }

    if (buffer_size == 0) {
      RegCloseKey(hkey);
      return std::string();
    }

    std::string buffer(buffer_size, '\0');
    result = RegQueryValueExA(hkey, key.c_str(), NULL, &type,
                              reinterpret_cast<BYTE*>(buffer.data()), &buffer_size);
    RegCloseKey(hkey);

    if (result != ERROR_SUCCESS || type != REG_SZ) {
      return std::nullopt;
    }

    if (buffer_size < buffer.size()) {
      buffer.resize(buffer_size);
    }
    if (!buffer.empty() && buffer.back() == '\0') {
      buffer.pop_back();
    }
    return buffer;
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    auto value = GetOptional(key);
    return value.has_value() ? *value : default_value;
  }

  bool Remove(const std::string& key) {
    HKEY hkey;
    LONG result = RegOpenKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, KEY_WRITE, &hkey);

    if (result != ERROR_SUCCESS) {
      if (result != ERROR_FILE_NOT_FOUND) {
        NATIVEAPI_LOG_WARN("Preferences", "RegOpenKeyExA failed in Remove, error=" << result);
      }
      return false;
    }

    result = RegDeleteValueA(hkey, key.c_str());
    RegCloseKey(hkey);

    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) {
      NATIVEAPI_LOG_WARN("Preferences", "RegDeleteValueA failed, error=" << result);
    }
    return result == ERROR_SUCCESS;
  }

  bool Clear() {
    // Delete the entire registry key
    LONG result = RegDeleteTreeA(HKEY_CURRENT_USER, registry_path_.c_str());

    // Recreate empty key
    if (result == ERROR_SUCCESS) {
      HKEY hkey;
      RegCreateKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, NULL, REG_OPTION_NON_VOLATILE,
                      KEY_WRITE, NULL, &hkey, NULL);
      RegCloseKey(hkey);
    } else if (result != ERROR_FILE_NOT_FOUND) {
      NATIVEAPI_LOG_WARN("Preferences", "RegDeleteTreeA failed, error=" << result);
    }

    return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
  }

  bool Contains(const std::string& key) const {
    HKEY hkey;
    LONG result = RegOpenKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, KEY_READ, &hkey);

    if (result != ERROR_SUCCESS) {
      return false;
    }

    result = RegQueryValueExA(hkey, key.c_str(), NULL, NULL, NULL, NULL);
    RegCloseKey(hkey);

    return result == ERROR_SUCCESS;
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;

    HKEY hkey;
    LONG result = RegOpenKeyExA(HKEY_CURRENT_USER, registry_path_.c_str(), 0, KEY_READ, &hkey);

    if (result != ERROR_SUCCESS) {
      return keys;
    }

    DWORD index = 0;
    char value_name[256];
    DWORD value_name_size;

    while (true) {
      value_name_size = sizeof(value_name);
      result = RegEnumValueA(hkey, index, value_name, &value_name_size, NULL, NULL, NULL, NULL);

      if (result == ERROR_NO_MORE_ITEMS) {
        break;
      }

      if (result == ERROR_SUCCESS) {
        keys.push_back(std::string(value_name));
      }

      index++;
    }

    RegCloseKey(hkey);
    return keys;
  }

  size_t GetSize() const { return GetKeys().size(); }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> result;
    auto keys = GetKeys();

    for (const auto& key : keys) {
      result[key] = Get(key, "");
    }

    return result;
  }

  const std::string& GetScope() const { return scope_; }

 private:
  std::string scope_;
  std::string registry_path_;
};

bool Preferences::IsSupported() {
  return true;
}

// Constructor implementations
Preferences::Preferences() : Preferences("default") {}

Preferences::Preferences(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

Preferences::~Preferences() = default;

// Interface implementation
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
