// clang-format off
#include <windows.h>
#include <dpapi.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <wincred.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "../shared/secure_storage_common.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

using namespace secure_storage_detail;

constexpr size_t kMaxEncryptedFileBytes = 262144;

struct ScopedLocalBuffer {
  BYTE* ptr = nullptr;
  DWORD size = 0;
  bool zero_on_free = false;
  ~ScopedLocalBuffer() {
    if (ptr) {
      if (zero_on_free && size > 0) {
        SecureZeroMemory(ptr, size);
      }
      LocalFree(ptr);
    }
  }
  ScopedLocalBuffer() = default;
  ScopedLocalBuffer(const ScopedLocalBuffer&) = delete;
  ScopedLocalBuffer& operator=(const ScopedLocalBuffer&) = delete;
};

struct ScopedWinHandle {
  HANDLE handle = INVALID_HANDLE_VALUE;
  ~ScopedWinHandle() {
    if (handle != INVALID_HANDLE_VALUE) {
      CloseHandle(handle);
    }
  }
  ScopedWinHandle() = default;
  explicit ScopedWinHandle(HANDLE h) : handle(h) {}
  ScopedWinHandle(const ScopedWinHandle&) = delete;
  ScopedWinHandle& operator=(const ScopedWinHandle&) = delete;
};

std::wstring ResolveLocalAppDataW() {
  PWSTR known_path = nullptr;
  const HRESULT hr =
      SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &known_path);
  if (SUCCEEDED(hr) && known_path) {
    std::wstring result(known_path);
    CoTaskMemFree(known_path);
    return result;
  }
  if (known_path) {
    CoTaskMemFree(known_path);
  }
  const DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
  if (needed > 1) {
    std::wstring env_path(needed, L'\0');
    const DWORD written = GetEnvironmentVariableW(L"LOCALAPPDATA", env_path.data(), needed);
    if (written > 0 && written < needed) {
      env_path.resize(written);
      return env_path;
    }
  }
  return {};
}

bool EnsureDirectoryW(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }
  const int res = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
  return res == ERROR_SUCCESS || res == ERROR_ALREADY_EXISTS || res == ERROR_FILE_EXISTS;
}

bool WriteFileAtomicallyW(const std::wstring& target_path, const BYTE* data, DWORD size,
                          bool overwrite) {
  static std::atomic<uint64_t> counter{0};
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
  const std::wstring tmp_path = target_path + L".tmp." + std::to_wstring(GetCurrentProcessId()) +
                                L"." + std::to_wstring(GetCurrentThreadId()) + L"." +
                                std::to_wstring(seq);
  {
    ScopedWinHandle file(CreateFileW(tmp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.handle == INVALID_HANDLE_VALUE) {
      return false;
    }
    DWORD offset = 0;
    while (offset < size) {
      DWORD written = 0;
      if (!WriteFile(file.handle, data + offset, size - offset, &written, nullptr) ||
          written == 0) {
        DeleteFileW(tmp_path.c_str());
        return false;
      }
      offset += written;
    }
    if (!FlushFileBuffers(file.handle)) {
      DeleteFileW(tmp_path.c_str());
      return false;
    }
  }
  if (!MoveFileExW(tmp_path.c_str(), target_path.c_str(),
                   MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0))) {
    DeleteFileW(tmp_path.c_str());
    return false;
  }
  return true;
}

SecureStorageStatus ReadFileBytesW(const std::wstring& path, std::vector<BYTE>& out) {
  out.clear();
  ScopedWinHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
  if (file.handle == INVALID_HANDLE_VALUE) {
    const DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
      return SecureStorageStatus::NotFound;
    }
    if (err == ERROR_ACCESS_DENIED) {
      return SecureStorageStatus::AccessDenied;
    }
    return SecureStorageStatus::IoError;
  }

  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file.handle, &size) || size.QuadPart < 0 ||
      static_cast<uint64_t>(size.QuadPart) > kMaxEncryptedFileBytes) {
    return SecureStorageStatus::AccessDenied;
  }
  out.resize(static_cast<size_t>(size.QuadPart));
  size_t offset = 0;
  while (offset < out.size()) {
    DWORD bytes_read = 0;
    const DWORD to_read = static_cast<DWORD>(out.size() - offset);
    if (!ReadFile(file.handle, out.data() + offset, to_read, &bytes_read, nullptr)) {
      out.clear();
      return SecureStorageStatus::IoError;
    }
    if (bytes_read == 0) {
      break;
    }
    offset += bytes_read;
  }
  out.resize(offset);
  return SecureStorageStatus::Ok;
}

SecureStorageStatus MapDpapiError(DWORD err) {
  switch (err) {
    case ERROR_ACCESS_DENIED:
    case ERROR_INVALID_DATA:
    case static_cast<DWORD>(NTE_BAD_KEY_STATE):
    case static_cast<DWORD>(NTE_BAD_DATA):
      return SecureStorageStatus::AccessDenied;
    case ERROR_INVALID_PARAMETER:
      return SecureStorageStatus::InvalidArgument;
    default:
      return SecureStorageStatus::AccessDenied;
  }
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(std::string scope)
      : scope_(std::move(scope)),
        entropy_("nativeapi.secstore:" + scope_),
        scope_hash_w_(StringToWString(HexSha256(scope_))) {
    if (IsValidScope(scope_))
      import_status_ = ImportCredentials();
  }

  ~Impl() = default;

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    std::lock_guard<std::mutex> lock(mutex_);
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return accessibility_;
  }

  std::wstring ScopeDirW() const {
    const std::wstring base = ResolveLocalAppDataW();
    if (base.empty() || scope_hash_w_.empty()) {
      return {};
    }
    return base + L"\\NativeAPI\\SecureStorage\\" + scope_hash_w_;
  }

  std::wstring KeyFilePathW(const std::string& key) const {
    const std::wstring dir = ScopeDirW();
    if (dir.empty()) {
      return {};
    }
    return dir + L"\\" + StringToWString(HexSha256(key)) + L".sec";
  }

  bool DecryptBlob(const std::vector<BYTE>& ciphertext,
                   WindowsPlaintextRecord& out_rec,
                   SecureStorageStatus& out_status) const {
    if (ciphertext.empty()) {
      out_status = SecureStorageStatus::AccessDenied;
      return false;
    }
    DATA_BLOB in_blob{};
    in_blob.cbData = static_cast<DWORD>(ciphertext.size());
    in_blob.pbData = const_cast<BYTE*>(ciphertext.data());

    DATA_BLOB entropy_blob{};
    entropy_blob.cbData = static_cast<DWORD>(entropy_.size());
    entropy_blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(entropy_.data()));

    DATA_BLOB out_blob{};
    if (!CryptUnprotectData(&in_blob, nullptr, &entropy_blob, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
      const DWORD err = GetLastError();
      NATIVEAPI_LOG_ERROR("SecureStorage", "CryptUnprotectData failed, error=" << err);
      out_status = MapDpapiError(err);
      return false;
    }
    ScopedLocalBuffer guard;
    guard.ptr = out_blob.pbData;
    guard.size = out_blob.cbData;
    guard.zero_on_free = true;

    if (!ParseWindowsRecord(out_blob.pbData, out_blob.cbData, out_rec)) {
      out_status = SecureStorageStatus::AccessDenied;
      return false;
    }
    out_status = SecureStorageStatus::Ok;
    return true;
  }

  // Import the former Credential Manager format on open. After a successful
  // import every operation uses the same DPAPI file path, including Clear.
  SecureStorageStatus ImportCredentials() {
    const auto user = StringToWString(scope_);
    const auto prefix = L"nativeapi:" + user + L":";
    if (prefix.size() > CRED_MAX_GENERIC_TARGET_NAME_LENGTH)
      return SecureStorageStatus::Ok;

    // Serialize the enumeration through deletion across instances. Only the
    // final character of a CredEnumerate filter can be a wildcard.
    static std::mutex import_mutex;
    std::lock_guard<std::mutex> lock(import_mutex);
    const auto filter = prefix.substr(0, prefix.find(L'*')) + L"*";
    DWORD count = 0;
    PCREDENTIALW* raw = nullptr;
    if (!CredEnumerateW(filter.c_str(), 0, &count, &raw)) {
      const DWORD error = GetLastError();
      if (error == ERROR_NOT_FOUND || error == ERROR_NO_SUCH_LOGON_SESSION)
        return SecureStorageStatus::Ok;
      return error == ERROR_ACCESS_DENIED ? SecureStorageStatus::AccessDenied
                                          : SecureStorageStatus::IoError;
    }
    std::unique_ptr<PCREDENTIALW, decltype(&CredFree)> credentials(raw, CredFree);
    for (DWORD i = 0; i < count; ++i) {
      const auto& cred = *raw[i];
      if (cred.Type != CRED_TYPE_GENERIC || !cred.TargetName)
        continue;
      const std::wstring target(cred.TargetName);
      if (target.compare(0, prefix.size(), prefix) != 0)
        continue;
      // The old writer stored the scope in UserName when it fit. Distinguish
      // scope "a:b" from a key starting with "b:" in scope "a".
      const auto expected_user = user.size() <= CRED_MAX_USERNAME_LENGTH ? user : L"";
      if (expected_user != (cred.UserName ? cred.UserName : L""))
        continue;

      const auto key = WStringToString(target.substr(prefix.size()));
      if (prefix + StringToWString(key) != target)
        return SecureStorageStatus::InvalidArgument;
      // A previous import may have committed the file before exiting. Never
      // overwrite a newer file, or delete the source if the file is unreadable.
      auto current = Read(key);
      if (current.status == SecureStorageStatus::NotFound) {
        std::string value;
        if (cred.CredentialBlobSize) {
          if (!cred.CredentialBlob)
            return SecureStorageStatus::IoError;
          value.assign(reinterpret_cast<const char*>(cred.CredentialBlob), cred.CredentialBlobSize);
        }
        if (!Set(key, value, false))
          return SecureStorageStatus::IoError;
        const auto verified = Read(key);
        if (verified.status != SecureStorageStatus::Ok || verified.value != value)
          return SecureStorageStatus::IoError;
      } else if (current.status != SecureStorageStatus::Ok) {
        return current.status;
      }
      if (!CredDeleteW(cred.TargetName, CRED_TYPE_GENERIC, 0) && GetLastError() != ERROR_NOT_FOUND)
        return SecureStorageStatus::IoError;
    }
    return SecureStorageStatus::Ok;
  }

  bool Set(const std::string& key, const std::string& value, bool overwrite = true) {
    if (!IsValidScope(scope_) || !IsValidKey(key) || !IsValidValueSize(value.size())) {
      return false;
    }
    const std::wstring dir = ScopeDirW();
    const std::wstring file_path = KeyFilePathW(key);
    if (dir.empty() || file_path.empty() || !EnsureDirectoryW(dir)) {
      return false;
    }

    WindowsPlaintextRecord rec;
    rec.accessibility = GetAccessibility();
    rec.key = key;
    rec.value = value;
    std::string plain = SerializeWindowsRecord(rec);

    DATA_BLOB in_blob{};
    in_blob.cbData = static_cast<DWORD>(plain.size());
    in_blob.pbData = reinterpret_cast<BYTE*>(plain.data());

    DATA_BLOB entropy_blob{};
    entropy_blob.cbData = static_cast<DWORD>(entropy_.size());
    entropy_blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(entropy_.data()));

    DATA_BLOB out_blob{};
    const BOOL ok = CryptProtectData(&in_blob, L"nativeapi.secure_storage", &entropy_blob, nullptr,
                                     nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out_blob);
    if (!plain.empty()) {
      SecureZeroMemory(plain.data(), plain.size());
    }
    if (!ok) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "CryptProtectData failed, error=" << GetLastError());
      return false;
    }

    ScopedLocalBuffer guard;
    guard.ptr = out_blob.pbData;
    guard.size = out_blob.cbData;

    if (!WriteFileAtomicallyW(file_path, out_blob.pbData, out_blob.cbData, overwrite)) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Atomic DPAPI file write failed");
      return false;
    }
    return true;
  }

  SecureReadResult Read(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }
    const std::wstring file_path = KeyFilePathW(key);
    if (file_path.empty()) {
      return {SecureStorageStatus::Unsupported, {}};
    }
    std::vector<BYTE> ciphertext;
    const SecureStorageStatus read_status = ReadFileBytesW(file_path, ciphertext);
    if (read_status == SecureStorageStatus::NotFound && import_status_ != SecureStorageStatus::Ok)
      return {import_status_, {}};
    if (read_status != SecureStorageStatus::Ok) {
      return {read_status, {}};
    }
    WindowsPlaintextRecord rec;
    SecureStorageStatus dec_status = SecureStorageStatus::Ok;
    if (!DecryptBlob(ciphertext, rec, dec_status)) {
      return {dec_status, {}};
    }
    if (rec.key != key) {
      return {SecureStorageStatus::AccessDenied, {}};
    }
    return {SecureStorageStatus::Ok, std::move(rec.value)};
  }

  bool Remove(const std::string& key) {
    if (import_status_ != SecureStorageStatus::Ok || !IsValidScope(scope_) || !IsValidKey(key)) {
      return false;
    }
    const std::wstring file_path = KeyFilePathW(key);
    if (file_path.empty()) {
      return false;
    }
    if (!DeleteFileW(file_path.c_str())) {
      const DWORD err = GetLastError();
      if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "DeleteFileW failed, error=" << err);
      }
      return false;
    }
    return true;
  }

  bool Clear() {
    if (import_status_ != SecureStorageStatus::Ok || !IsValidScope(scope_)) {
      return false;
    }
    const std::wstring dir = ScopeDirW();
    if (dir.empty()) {
      return false;
    }
    const DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
      return true;
    }
    WIN32_FIND_DATAW find_data{};
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &find_data);
    if (find == INVALID_HANDLE_VALUE) {
      return true;
    }
    bool all_ok = true;
    do {
      const std::wstring name(find_data.cFileName);
      if (name == L"." || name == L"..") {
        continue;
      }
      if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        const std::wstring child = dir + L"\\" + name;
        if (!DeleteFileW(child.c_str())) {
          const DWORD err = GetLastError();
          if (err != ERROR_FILE_NOT_FOUND) {
            all_ok = false;
          }
        }
      }
    } while (FindNextFileW(find, &find_data));
    FindClose(find);
    RemoveDirectoryW(dir.c_str());
    return all_ok;
  }

  bool Contains(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return false;
    }
    const std::wstring file_path = KeyFilePathW(key);
    if (file_path.empty()) {
      return false;
    }
    const DWORD attrs = GetFileAttributesW(file_path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    for (const auto& entry : GetAll()) {
      keys.push_back(entry.first);
    }
    return keys;
  }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> values;
    if (!IsValidScope(scope_)) {
      return values;
    }
    const std::wstring dir = ScopeDirW();
    if (dir.empty()) {
      return values;
    }
    WIN32_FIND_DATAW find_data{};
    HANDLE find = FindFirstFileW((dir + L"\\*.sec").c_str(), &find_data);
    if (find == INVALID_HANDLE_VALUE) {
      return values;
    }
    do {
      if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        continue;
      }
      const std::wstring file_name(find_data.cFileName);
      if (file_name.size() <= 4) {
        continue;
      }
      const std::string expected_hash =
          WStringToString(file_name.substr(0, file_name.size() - 4));
      std::vector<BYTE> ciphertext;
      if (ReadFileBytesW(dir + L"\\" + file_name, ciphertext) != SecureStorageStatus::Ok) {
        continue;
      }
      WindowsPlaintextRecord rec;
      SecureStorageStatus dec_status = SecureStorageStatus::Ok;
      if (DecryptBlob(ciphertext, rec, dec_status) && HexSha256(rec.key) == expected_hash) {
        values.emplace(std::move(rec.key), std::move(rec.value));
      }
    } while (FindNextFileW(find, &find_data));
    FindClose(find);
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  std::string entropy_;
  std::wstring scope_hash_w_;
  SecureStorageStatus import_status_ = SecureStorageStatus::Ok;
  mutable std::mutex mutex_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  return !ResolveLocalAppDataW().empty();
}

SecureStorage::SecureStorage() : SecureStorage("default") {}

SecureStorage::SecureStorage(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

SecureStorage::~SecureStorage() = default;

void SecureStorage::SetAccessibility(SecureStorageAccessibility accessibility) {
  pimpl_->SetAccessibility(accessibility);
}

SecureStorageAccessibility SecureStorage::GetAccessibility() const {
  return pimpl_->GetAccessibility();
}

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

SecureReadResult SecureStorage::Read(const std::string& key) const {
  return pimpl_->Read(key);
}

bool SecureStorage::Remove(const std::string& key) {
  return pimpl_->Remove(key);
}

bool SecureStorage::Clear() {
  return pimpl_->Clear();
}

bool SecureStorage::Contains(const std::string& key) const {
  return pimpl_->Contains(key);
}

std::vector<std::string> SecureStorage::GetKeys() const {
  return pimpl_->GetKeys();
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
