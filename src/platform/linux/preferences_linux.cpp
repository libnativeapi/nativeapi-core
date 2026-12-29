#include <pwd.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include "../../foundation/log.h"
#include "../../preferences.h"

namespace nativeapi {

class Preferences::Impl {
  // C and C++ handles for the same file must see each other's writes. Keep the
  // cache only while the file is open, and serialize writes per file.
  using Values = std::map<std::string, std::string>;
  struct Store {
    std::mutex mutex;
    Values data;
  };

 public:
  explicit Impl(const std::string& scope) : scope_(scope) {
    // Use XDG Base Directory Specification
    const char* xdg_config_home = getenv("XDG_CONFIG_HOME");
    std::string config_dir;

    if (xdg_config_home && *xdg_config_home) {
      config_dir = std::string(xdg_config_home);
    } else {
      const char* home = getenv("HOME");
      if (!home) {
        struct passwd* pw = getpwuid(getuid());
        home = (pw && pw->pw_dir) ? pw->pw_dir : "/tmp";
      }
      config_dir = std::string(home) + "/.config";
    }

    config_dir += "/nativeapi";

    std::error_code error;
    std::filesystem::create_directories(config_dir, error);
    if (error) {
      NATIVEAPI_LOG_ERROR("Preferences", "Failed to create settings directory: " << error.message());
    }
    config_file_ = config_dir + "/preferences_" + scope + ".conf";

    static std::mutex registry_mutex;
    static std::map<std::string, std::weak_ptr<Store>> stores;
    std::lock_guard<std::mutex> lock(registry_mutex);
    for (auto it = stores.begin(); it != stores.end();) {
      if (it->second.expired()) {
        it = stores.erase(it);
      } else {
        ++it;
      }
    }
    auto& slot = stores[config_file_];
    store_ = slot.lock();
    if (!store_) {
      store_ = std::make_shared<Store>();
      LoadFromFile(store_->data);
      slot = store_;
    }
  }

  bool Set(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(store_->mutex);
    Values next = store_->data;
    next[key] = value;
    return SaveToFile(std::move(next));
  }

  std::optional<std::string> GetOptional(const std::string& key) const {
    std::lock_guard<std::mutex> lock(store_->mutex);
    auto it = store_->data.find(key);
    if (it != store_->data.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    auto value = GetOptional(key);
    return value.has_value() ? *value : default_value;
  }

  bool Remove(const std::string& key) {
    std::lock_guard<std::mutex> lock(store_->mutex);
    Values next = store_->data;
    return next.erase(key) != 0 && SaveToFile(std::move(next));
  }

  bool Clear() {
    std::lock_guard<std::mutex> lock(store_->mutex);
    return SaveToFile({});
  }

  bool Contains(const std::string& key) const {
    std::lock_guard<std::mutex> lock(store_->mutex);
    return store_->data.count(key) != 0;
  }

  std::vector<std::string> GetKeys() const {
    std::lock_guard<std::mutex> lock(store_->mutex);
    std::vector<std::string> keys;
    keys.reserve(store_->data.size());

    for (const auto& pair : store_->data) {
      keys.push_back(pair.first);
    }

    return keys;
  }

  size_t GetSize() const {
    std::lock_guard<std::mutex> lock(store_->mutex);
    return store_->data.size();
  }

  std::map<std::string, std::string> GetAll() const {
    std::lock_guard<std::mutex> lock(store_->mutex);
    return store_->data;
  }

  const std::string& GetScope() const { return scope_; }

 private:
  static std::string UnescapeNewlines(const std::string& raw) {
    if (raw.find("\\n") == std::string::npos) {
      return raw;
    }
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
      if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n') {
        out.push_back('\n');
        ++i;
      } else {
        out.push_back(raw[i]);
      }
    }
    return out;
  }

  static void WriteEscaped(std::ostream& out, const std::string& value) {
    size_t start = 0;
    while (start < value.size()) {
      size_t nl = value.find('\n', start);
      if (nl == std::string::npos) {
        out.write(value.data() + start, static_cast<std::streamsize>(value.size() - start));
        break;
      }
      if (nl > start) {
        out.write(value.data() + start, static_cast<std::streamsize>(nl - start));
      }
      out.write("\\n", 2);
      start = nl + 1;
    }
  }

  bool LoadFromFile(Values& data) const {
    std::ifstream file(config_file_);
    if (!file.is_open()) {
      return false;
    }

    std::string line;
    while (std::getline(file, line)) {
      // Skip empty lines and comments
      if (line.empty() || line[0] == '#') {
        continue;
      }

      // Parse key=value
      size_t pos = line.find('=');
      if (pos != std::string::npos) {
        std::string key = line.substr(0, pos);
        std::string value = UnescapeNewlines(line.substr(pos + 1));
        data[std::move(key)] = std::move(value);
      }
    }

    file.close();
    return true;
  }

  // Publish the new snapshot to the other handles only after a successful write.
  bool SaveToFile(Values next) {
    std::ofstream file(config_file_);
    if (!file.is_open()) {
      NATIVEAPI_LOG_ERROR("Preferences",
                          "Failed to open preferences file for writing: " << config_file_);
      return false;
    }

    file << "# NativeAPI Preferences - " << scope_ << '\n';

    for (const auto& pair : next) {
      file << pair.first << '=';
      WriteEscaped(file, pair.second);
      file << '\n';
    }

    file.close();
    if (!file.good()) {
      return false;
    }
    store_->data.swap(next);
    return true;
  }

  std::string scope_;
  std::string config_file_;
  std::shared_ptr<Store> store_;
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
