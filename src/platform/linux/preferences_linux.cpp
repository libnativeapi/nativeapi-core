#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include "../../foundation/log.h"
#include "../../preferences.h"

namespace nativeapi {

class Preferences::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {
    // Use XDG Base Directory Specification
    const char* xdg_config_home = getenv("XDG_CONFIG_HOME");
    std::string config_dir;

    if (xdg_config_home) {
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

    // Create directory if it doesn't exist
    mkdir(config_dir.c_str(), 0755);

    config_file_ = config_dir + "/preferences_" + scope + ".conf";

    // Load existing preferences
    LoadFromFile();
  }

  ~Impl() {
    if (dirty_) {
      SaveToFile();
    }
  }

  bool Set(const std::string& key, const std::string& value) {
    data_[key] = value;
    dirty_ = true;
    return SaveToFile();
  }

  std::optional<std::string> GetOptional(const std::string& key) const {
    auto it = data_.find(key);
    if (it != data_.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    auto value = GetOptional(key);
    return value.has_value() ? *value : default_value;
  }

  bool Remove(const std::string& key) {
    auto it = data_.find(key);
    if (it != data_.end()) {
      data_.erase(it);
      dirty_ = true;
      return SaveToFile();
    }
    return false;
  }

  bool Clear() {
    data_.clear();
    dirty_ = true;
    return SaveToFile();
  }

  bool Contains(const std::string& key) const { return data_.find(key) != data_.end(); }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    keys.reserve(data_.size());

    for (const auto& pair : data_) {
      keys.push_back(pair.first);
    }

    return keys;
  }

  size_t GetSize() const { return data_.size(); }

  std::map<std::string, std::string> GetAll() const { return data_; }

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

  bool LoadFromFile() {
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
        data_[std::move(key)] = std::move(value);
      }
    }

    file.close();
    return true;
  }

  bool SaveToFile() const {
    std::ofstream file(config_file_);
    if (!file.is_open()) {
      NATIVEAPI_LOG_ERROR("Preferences",
                          "Failed to open preferences file for writing: " << config_file_);
      return false;
    }

    file << "# NativeAPI Preferences - " << scope_ << '\n';

    for (const auto& pair : data_) {
      file << pair.first << '=';
      WriteEscaped(file, pair.second);
      file << '\n';
    }

    file.close();
    if (file.good()) {
      dirty_ = false;
    }
    return true;
  }

  std::string scope_;
  std::string config_file_;
  mutable std::map<std::string, std::string> data_;
  mutable bool dirty_ = false;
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
