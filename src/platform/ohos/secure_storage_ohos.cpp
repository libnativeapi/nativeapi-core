#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "../shared/secure_storage_common.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <asset/asset_api.h>
#include <dirent.h>
#include <fcntl.h>
#include <huks/native_huks_api.h>
#include <huks/native_huks_param.h>
#include <huks/native_huks_type.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

using namespace secure_storage_detail;

constexpr size_t kHuksUpdateChunkBytes = 16384;
constexpr size_t kHuksMaxAliasBytes = 128;
constexpr const char* kDefaultEl2FilesDir = "/data/storage/el2/base/files";

Asset_Attr Bytes(Asset_Tag tag, const std::string& text) {
  Asset_Attr attr{};
  attr.tag = tag;
  attr.value.blob = {static_cast<uint32_t>(text.size()),
                     reinterpret_cast<uint8_t*>(const_cast<char*>(text.data()))};
  return attr;
}

Asset_Attr Number(Asset_Tag tag, uint32_t number) {
  Asset_Attr attr{};
  attr.tag = tag;
  attr.value.u32 = number;
  return attr;
}

struct AssetResults {
  Asset_ResultSet value{};
  ~AssetResults() { OH_Asset_FreeResultSet(&value); }
};

std::optional<std::string> AssetBlob(const Asset_Result& result, Asset_Tag tag) {
  auto* attr = OH_Asset_ParseAttr(&result, tag);
  if (!attr || (!attr->value.blob.data && attr->value.blob.size)) {
    return std::nullopt;
  }
  return attr->value.blob.size
             ? std::string(reinterpret_cast<char*>(attr->value.blob.data), attr->value.blob.size)
             : std::string{};
}

uint32_t AssetAccessibility(SecureStorageAccessibility accessibility) {
  switch (accessibility) {
    case SecureStorageAccessibility::WhenUnlocked:
    case SecureStorageAccessibility::WhenUnlockedThisDeviceOnly:
      return ASSET_ACCESSIBILITY_DEVICE_UNLOCKED;
    case SecureStorageAccessibility::AfterFirstUnlock:
    case SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly:
    default:
      return ASSET_ACCESSIBILITY_DEVICE_FIRST_UNLOCKED;
  }
}

SecureStorageStatus MapAssetError(int32_t status) {
  switch (status) {
    case ASSET_SUCCESS:
      return SecureStorageStatus::Ok;
    case ASSET_NOT_FOUND:
      return SecureStorageStatus::NotFound;
    case ASSET_STATUS_MISMATCH:
      return SecureStorageStatus::DeviceLocked;
    case ASSET_PERMISSION_DENIED:
    case ASSET_ACCESS_DENIED:
    case ASSET_DATA_CORRUPTED:
    case ASSET_CRYPTO_ERROR:
      return SecureStorageStatus::AccessDenied;
    case ASSET_INVALID_ARGUMENT:
      return SecureStorageStatus::InvalidArgument;
    case ASSET_SERVICE_UNAVAILABLE:
    case ASSET_UNSUPPORTED:
      return SecureStorageStatus::Unsupported;
    default:
      return SecureStorageStatus::IoError;
  }
}

SecureStorageStatus MapHuksError(int32_t code) {
  switch (code) {
    case OH_HUKS_SUCCESS:
      return SecureStorageStatus::Ok;
    case OH_HUKS_ERR_CODE_ITEM_NOT_EXIST:
    case OH_HUKS_ERR_CODE_CRYPTO_FAIL:
    case OH_HUKS_ERR_CODE_PERMISSION_FAIL:
      return SecureStorageStatus::AccessDenied;
    case OH_HUKS_ERR_CODE_DEVICE_PASSWORD_UNSET:
    case OH_HUKS_ERR_CODE_CREDENTIAL_NOT_EXIST:
      return SecureStorageStatus::DeviceLocked;
    case OH_HUKS_ERR_CODE_ILLEGAL_ARGUMENT:
      return SecureStorageStatus::InvalidArgument;
    case OH_HUKS_ERR_CODE_FEATURE_NOT_SUPPORTED:
      return SecureStorageStatus::Unsupported;
    default:
      return SecureStorageStatus::IoError;
  }
}

struct ScopedHuksParamSet {
  OH_Huks_ParamSet* ptr = nullptr;
  ~ScopedHuksParamSet() {
    if (ptr) {
      OH_Huks_FreeParamSet(&ptr);
    }
  }
  ScopedHuksParamSet() = default;
  ScopedHuksParamSet(const ScopedHuksParamSet&) = delete;
  ScopedHuksParamSet& operator=(const ScopedHuksParamSet&) = delete;
};

bool BuildParamSet(const std::vector<OH_Huks_Param>& params, ScopedHuksParamSet& out) {
  if (OH_Huks_InitParamSet(&out.ptr).errorCode != OH_HUKS_SUCCESS) {
    return false;
  }
  if (!params.empty()) {
    if (OH_Huks_AddParams(out.ptr, params.data(), static_cast<uint32_t>(params.size())).errorCode !=
        OH_HUKS_SUCCESS) {
      return false;
    }
  }
  return OH_Huks_BuildParamSet(&out.ptr).errorCode == OH_HUKS_SUCCESS;
}

OH_Huks_Param HuksU32(uint32_t tag, uint32_t val) {
  OH_Huks_Param p{};
  p.tag = tag;
  p.uint32Param = val;
  return p;
}

OH_Huks_Param HuksBlobParam(uint32_t tag, const uint8_t* data, size_t size) {
  OH_Huks_Param p{};
  p.tag = tag;
  p.blob.size = static_cast<uint32_t>(size);
  p.blob.data = const_cast<uint8_t*>(data);
  return p;
}

bool FillRandomBytes(uint8_t* dst, size_t len) {
  const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return false;
  }
  size_t total = 0;
  while (total < len) {
    const ssize_t n = read(fd, dst + total, len - total);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      close(fd);
      return false;
    }
    if (n == 0) {
      close(fd);
      return false;
    }
    total += static_cast<size_t>(n);
  }
  close(fd);
  return true;
}

bool EnsureDirectory(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  struct stat st{};
  if (stat(path.c_str(), &st) == 0) {
    return S_ISDIR(st.st_mode);
  }
  const size_t slash = path.find_last_of('/');
  if (slash != std::string::npos && slash > 0) {
    if (!EnsureDirectory(path.substr(0, slash))) {
      return false;
    }
  }
  if (mkdir(path.c_str(), 0700) == 0 || errno == EEXIST) {
    return true;
  }
  return false;
}

bool WriteFileAtomically(const std::string& final_path, const uint8_t* data, size_t size) {
  const std::string tmp_path = final_path + ".tmp";
  const int fd = open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) {
    return false;
  }
  size_t written = 0;
  while (written < size) {
    const ssize_t n = write(fd, data + written, size - written);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      close(fd);
      unlink(tmp_path.c_str());
      return false;
    }
    written += static_cast<size_t>(n);
  }
  if (fsync(fd) != 0) {
    close(fd);
    unlink(tmp_path.c_str());
    return false;
  }
  if (close(fd) != 0) {
    unlink(tmp_path.c_str());
    return false;
  }
  if (rename(tmp_path.c_str(), final_path.c_str()) != 0) {
    unlink(tmp_path.c_str());
    return false;
  }
  return true;
}

bool ReadFileExact(const std::string& path,
                   size_t expected_size,
                   std::vector<uint8_t>& out_data,
                   bool& out_missing) {
  out_missing = false;
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    out_missing = (errno == ENOENT);
    return false;
  }
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      static_cast<uint64_t>(st.st_size) != static_cast<uint64_t>(expected_size)) {
    close(fd);
    return false;
  }
  out_data.resize(expected_size);
  size_t offset = 0;
  while (offset < expected_size) {
    const ssize_t n = read(fd, out_data.data() + offset, expected_size - offset);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      close(fd);
      out_data.clear();
      return false;
    }
    if (n == 0) {
      close(fd);
      out_data.clear();
      return false;
    }
    offset += static_cast<size_t>(n);
  }
  close(fd);
  return true;
}

std::string ResolveSandboxFilesDir() {
  static std::mutex dir_mutex;
  static std::string cached_dir;
  {
    std::lock_guard<std::mutex> lock(dir_mutex);
    if (!cached_dir.empty()) {
      return cached_dir;
    }
  }
  std::string resolved;
  ohos::WithContext([&](napi_env env, napi_value context) {
    resolved = ohos::js::StringProperty(env, context, "filesDir");
  });
  if (!resolved.empty()) {
    std::lock_guard<std::mutex> lock(dir_mutex);
    cached_dir = resolved;
    return cached_dir;
  }
  return kDefaultEl2FilesDir;
}

std::string BuildHuksKeyAlias(const std::string& scope) {
  const std::string direct = "nativeapi.huks." + scope;
  if (direct.size() <= kHuksMaxAliasBytes) {
    return direct;
  }
  return "nativeapi.huks." + HexSha256(scope);
}

bool EnsureHuksMasterKey(const std::string& alias) {
  OH_Huks_Blob alias_blob{static_cast<uint32_t>(alias.size()),
                          reinterpret_cast<uint8_t*>(const_cast<char*>(alias.data()))};
  ScopedHuksParamSet check_params;
  if (!BuildParamSet({}, check_params)) {
    return false;
  }
  const OH_Huks_Result exist_res = OH_Huks_IsKeyItemExist(&alias_blob, check_params.ptr);
  if (exist_res.errorCode == OH_HUKS_SUCCESS) {
    return true;
  }
  if (exist_res.errorCode != OH_HUKS_ERR_CODE_ITEM_NOT_EXIST) {
    NATIVEAPI_LOG_ERROR("SecureStorage",
                        "OH_Huks_IsKeyItemExist failed, error=" << exist_res.errorCode);
    return false;
  }

  std::vector<OH_Huks_Param> gen_list = {
      HuksU32(OH_HUKS_TAG_ALGORITHM, OH_HUKS_ALG_AES),
      HuksU32(OH_HUKS_TAG_KEY_SIZE, OH_HUKS_AES_KEY_SIZE_256),
      HuksU32(OH_HUKS_TAG_PURPOSE, OH_HUKS_KEY_PURPOSE_ENCRYPT | OH_HUKS_KEY_PURPOSE_DECRYPT),
      HuksU32(OH_HUKS_TAG_BLOCK_MODE, OH_HUKS_MODE_GCM),
      HuksU32(OH_HUKS_TAG_PADDING, OH_HUKS_PADDING_NONE),
  };
#ifdef OH_HUKS_TAG_AUTH_STORAGE_LEVEL
  gen_list.push_back(HuksU32(OH_HUKS_TAG_AUTH_STORAGE_LEVEL, OH_HUKS_AUTH_STORAGE_LEVEL_CE));
#endif
  ScopedHuksParamSet gen_params;
  if (!BuildParamSet(gen_list, gen_params)) {
    return false;
  }
  const OH_Huks_Result gen_res = OH_Huks_GenerateKeyItem(&alias_blob, gen_params.ptr, nullptr);
  if (gen_res.errorCode != OH_HUKS_SUCCESS) {
    NATIVEAPI_LOG_ERROR("SecureStorage",
                        "OH_Huks_GenerateKeyItem failed, error=" << gen_res.errorCode);
    return false;
  }
  return true;
}

bool HuksAesGcmEncrypt(const std::string& alias,
                       const std::array<uint8_t, kGcmIvBytes>& iv,
                       const std::string& aad,
                       const std::string& plaintext,
                       std::vector<uint8_t>& out_ciphertext,
                       std::array<uint8_t, kGcmTagBytes>& out_tag) {
  OH_Huks_Blob alias_blob{static_cast<uint32_t>(alias.size()),
                          reinterpret_cast<uint8_t*>(const_cast<char*>(alias.data()))};
  std::vector<OH_Huks_Param> params_list = {
      HuksU32(OH_HUKS_TAG_ALGORITHM, OH_HUKS_ALG_AES),
      HuksU32(OH_HUKS_TAG_KEY_SIZE, OH_HUKS_AES_KEY_SIZE_256),
      HuksU32(OH_HUKS_TAG_PURPOSE, OH_HUKS_KEY_PURPOSE_ENCRYPT),
      HuksU32(OH_HUKS_TAG_BLOCK_MODE, OH_HUKS_MODE_GCM),
      HuksU32(OH_HUKS_TAG_PADDING, OH_HUKS_PADDING_NONE),
      HuksBlobParam(OH_HUKS_TAG_NONCE, iv.data(), iv.size()),
      HuksBlobParam(OH_HUKS_TAG_ASSOCIATED_DATA,
                    reinterpret_cast<const uint8_t*>(aad.data()), aad.size()),
  };
  ScopedHuksParamSet param_set;
  if (!BuildParamSet(params_list, param_set)) {
    return false;
  }

  uint8_t handle_buf[sizeof(uint64_t)] = {};
  OH_Huks_Blob handle{sizeof(handle_buf), handle_buf};
  uint8_t token_buf[1] = {};
  OH_Huks_Blob token{0, token_buf};
  const OH_Huks_Result init_res = OH_Huks_InitSession(&alias_blob, param_set.ptr, &handle, &token);
  if (init_res.errorCode != OH_HUKS_SUCCESS) {
    NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_InitSession (encrypt) failed, error="
                                             << init_res.errorCode);
    return false;
  }

  std::vector<uint8_t> combined;
  combined.reserve(plaintext.size() + kGcmTagBytes);
  std::vector<uint8_t> chunk_out(kHuksUpdateChunkBytes + 64);

  size_t offset = 0;
  while (offset < plaintext.size()) {
    const size_t chunk_len = std::min(kHuksUpdateChunkBytes, plaintext.size() - offset);
    OH_Huks_Blob in_blob{
        static_cast<uint32_t>(chunk_len),
        reinterpret_cast<uint8_t*>(const_cast<char*>(plaintext.data() + offset))};
    OH_Huks_Blob out_blob{static_cast<uint32_t>(chunk_out.size()), chunk_out.data()};
    const OH_Huks_Result upd_res = OH_Huks_UpdateSession(&handle, param_set.ptr, &in_blob, &out_blob);
    if (upd_res.errorCode != OH_HUKS_SUCCESS) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_UpdateSession (encrypt) failed, error="
                                               << upd_res.errorCode);
      OH_Huks_AbortSession(&handle, param_set.ptr);
      return false;
    }
    combined.insert(combined.end(), chunk_out.begin(), chunk_out.begin() + out_blob.size);
    offset += chunk_len;
  }

  std::vector<uint8_t> finish_out(kHuksUpdateChunkBytes + kGcmTagBytes + 64);
  OH_Huks_Blob empty_in{0, nullptr};
  OH_Huks_Blob finish_blob{static_cast<uint32_t>(finish_out.size()), finish_out.data()};
  const OH_Huks_Result fin_res =
      OH_Huks_FinishSession(&handle, param_set.ptr, &empty_in, &finish_blob);
  if (fin_res.errorCode != OH_HUKS_SUCCESS) {
    NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_FinishSession (encrypt) failed, error="
                                             << fin_res.errorCode);
    return false;
  }
  combined.insert(combined.end(), finish_out.begin(), finish_out.begin() + finish_blob.size);

  if (combined.size() != plaintext.size() + kGcmTagBytes) {
    NATIVEAPI_LOG_ERROR("SecureStorage", "Unexpected HUKS AES-GCM ciphertext size: "
                                             << combined.size()
                                             << " expected=" << (plaintext.size() + kGcmTagBytes));
    return false;
  }
  out_ciphertext.assign(combined.begin(), combined.begin() + plaintext.size());
  std::memcpy(out_tag.data(), combined.data() + plaintext.size(), kGcmTagBytes);
  return true;
}

SecureStorageStatus HuksAesGcmDecrypt(const std::string& alias,
                                      const std::array<uint8_t, kGcmIvBytes>& iv,
                                      const std::array<uint8_t, kGcmTagBytes>& tag,
                                      const std::string& aad,
                                      const std::vector<uint8_t>& ciphertext,
                                      std::string& out_plaintext) {
  OH_Huks_Blob alias_blob{static_cast<uint32_t>(alias.size()),
                          reinterpret_cast<uint8_t*>(const_cast<char*>(alias.data()))};
  std::vector<OH_Huks_Param> params_list = {
      HuksU32(OH_HUKS_TAG_ALGORITHM, OH_HUKS_ALG_AES),
      HuksU32(OH_HUKS_TAG_KEY_SIZE, OH_HUKS_AES_KEY_SIZE_256),
      HuksU32(OH_HUKS_TAG_PURPOSE, OH_HUKS_KEY_PURPOSE_DECRYPT),
      HuksU32(OH_HUKS_TAG_BLOCK_MODE, OH_HUKS_MODE_GCM),
      HuksU32(OH_HUKS_TAG_PADDING, OH_HUKS_PADDING_NONE),
      HuksBlobParam(OH_HUKS_TAG_NONCE, iv.data(), iv.size()),
      HuksBlobParam(OH_HUKS_TAG_ASSOCIATED_DATA,
                    reinterpret_cast<const uint8_t*>(aad.data()), aad.size()),
      HuksBlobParam(OH_HUKS_TAG_AE_TAG, tag.data(), tag.size()),
  };
  ScopedHuksParamSet param_set;
  if (!BuildParamSet(params_list, param_set)) {
    return SecureStorageStatus::IoError;
  }

  uint8_t handle_buf[sizeof(uint64_t)] = {};
  OH_Huks_Blob handle{sizeof(handle_buf), handle_buf};
  uint8_t token_buf[1] = {};
  OH_Huks_Blob token{0, token_buf};
  const OH_Huks_Result init_res = OH_Huks_InitSession(&alias_blob, param_set.ptr, &handle, &token);
  if (init_res.errorCode != OH_HUKS_SUCCESS) {
    NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_InitSession (decrypt) failed, error="
                                             << init_res.errorCode);
    return MapHuksError(init_res.errorCode);
  }

  std::string plain;
  plain.reserve(ciphertext.size());
  std::vector<uint8_t> chunk_out(kHuksUpdateChunkBytes + 64);

  size_t offset = 0;
  while (offset < ciphertext.size()) {
    const size_t chunk_len = std::min(kHuksUpdateChunkBytes, ciphertext.size() - offset);
    OH_Huks_Blob in_blob{static_cast<uint32_t>(chunk_len),
                         const_cast<uint8_t*>(ciphertext.data() + offset)};
    OH_Huks_Blob out_blob{static_cast<uint32_t>(chunk_out.size()), chunk_out.data()};
    const OH_Huks_Result upd_res = OH_Huks_UpdateSession(&handle, param_set.ptr, &in_blob, &out_blob);
    if (upd_res.errorCode != OH_HUKS_SUCCESS) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_UpdateSession (decrypt) failed, error="
                                               << upd_res.errorCode);
      OH_Huks_AbortSession(&handle, param_set.ptr);
      return MapHuksError(upd_res.errorCode);
    }
    plain.append(reinterpret_cast<const char*>(chunk_out.data()), out_blob.size);
    offset += chunk_len;
  }

  std::vector<uint8_t> finish_out(kHuksUpdateChunkBytes + 64);
  OH_Huks_Blob empty_in{0, nullptr};
  OH_Huks_Blob finish_blob{static_cast<uint32_t>(finish_out.size()), finish_out.data()};
  const OH_Huks_Result fin_res =
      OH_Huks_FinishSession(&handle, param_set.ptr, &empty_in, &finish_blob);
  if (fin_res.errorCode != OH_HUKS_SUCCESS) {
    NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Huks_FinishSession (decrypt) failed, error="
                                             << fin_res.errorCode);
    return MapHuksError(fin_res.errorCode);
  }
  plain.append(reinterpret_cast<const char*>(finish_out.data()), finish_blob.size);
  out_plaintext = std::move(plain);
  return SecureStorageStatus::Ok;
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(std::string scope)
      : scope_(std::move(scope)),
        prefix_("nativeapi.secure.v1:" + std::to_string(scope_.size()) + ":" + scope_ + ":"),
        scope_hash_(HexSha256(scope_)),
        huks_alias_(BuildHuksKeyAlias(scope_)) {}

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    std::lock_guard<std::mutex> lock(mutex_);
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return accessibility_;
  }

  bool ValidScope() const { return prefix_.size() < 256 && IsValidScope(scope_); }

  bool ValidKey(const std::string& key) const {
    return ValidScope() && prefix_.size() + key.size() <= 256 && IsValidKey(key);
  }

  std::string ScopeEnvelopeDir() const {
    return ResolveSandboxFilesDir() + "/.nativeapi_secstore/" + scope_hash_;
  }

  std::string EnvelopeFilePath(const std::array<uint8_t, kOhosFileIdBytes>& file_id) const {
    return ScopeEnvelopeDir() + "/" + HexEncode(file_id.data(), file_id.size()) + ".enc";
  }

  std::vector<Asset_Attr> Query() const {
    return {Bytes(ASSET_TAG_DATA_LABEL_CRITICAL_1, prefix_)};
  }

  std::optional<OhosEnvelopeRecord> LookupExistingEnvelope(const std::string& key) const {
    if (!ValidKey(key)) {
      return std::nullopt;
    }
    const std::string alias = prefix_ + key;
    auto query = Query();
    query.push_back(Bytes(ASSET_TAG_ALIAS, alias));
    query.push_back(Number(ASSET_TAG_RETURN_TYPE, ASSET_RETURN_ALL));
    AssetResults result;
    if (OH_Asset_Query(query.data(), query.size(), &result.value) != ASSET_SUCCESS ||
        result.value.count != 1) {
      return std::nullopt;
    }
    const auto secret = AssetBlob(result.value.results[0], ASSET_TAG_SECRET);
    if (!secret) {
      return std::nullopt;
    }
    OhosEnvelopeRecord rec;
    if (ParseOhosEnvelope(*secret, rec)) {
      return rec;
    }
    return std::nullopt;
  }

  bool Set(const std::string& key, const std::string& value) {
    if (!ValidKey(key) || !IsValidValueSize(value.size())) {
      return false;
    }

    const auto previous_envelope = LookupExistingEnvelope(key);
    const uint32_t asset_acc = AssetAccessibility(GetAccessibility());
    const std::string alias = prefix_ + key;

    if (value.size() <= kOhosAssetMaxValueBytes) {
      // Fast path (<= 1023 bytes): direct OH_Asset storage with 0x01 marker.
      const std::string secret = std::string(1, static_cast<char>(kOhosMarkerDirect)) + value;
      auto attrs = Query();
      attrs.push_back(Bytes(ASSET_TAG_ALIAS, alias));
      attrs.push_back(Bytes(ASSET_TAG_SECRET, secret));
      attrs.push_back(Number(ASSET_TAG_ACCESSIBILITY, asset_acc));
      attrs.push_back(Number(ASSET_TAG_CONFLICT_RESOLUTION, ASSET_CONFLICT_OVERWRITE));
      const auto status = OH_Asset_Add(attrs.data(), attrs.size());
      if (status != ASSET_SUCCESS) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Add failed, status=" << status);
        return false;
      }
      if (previous_envelope) {
        unlink(EnvelopeFilePath(previous_envelope->file_id).c_str());
      }
      return true;
    }

    // Envelope path (> 1023 bytes, up to 64 KiB): TEE HUKS AES-256-GCM + sandbox ciphertext.
    if (!EnsureHuksMasterKey(huks_alias_)) {
      return false;
    }
    OhosEnvelopeRecord rec;
    if (!FillRandomBytes(rec.iv.data(), rec.iv.size()) ||
        !FillRandomBytes(rec.file_id.data(), rec.file_id.size())) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Failed to generate random IV/file ID");
      return false;
    }
    const std::string aad = BuildAad(scope_, key);
    std::vector<uint8_t> ciphertext;
    if (!HuksAesGcmEncrypt(huks_alias_, rec.iv, aad, value, ciphertext, rec.tag)) {
      return false;
    }
    rec.ciphertext_len = static_cast<uint32_t>(ciphertext.size());
    rec.ciphertext_sha256 = Sha256(ciphertext.data(), ciphertext.size());

    const std::string scope_dir = ScopeEnvelopeDir();
    if (!EnsureDirectory(scope_dir)) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Failed to create OHOS secstore directory: " << scope_dir);
      return false;
    }
    const std::string enc_path = EnvelopeFilePath(rec.file_id);
    if (!WriteFileAtomically(enc_path, ciphertext.data(), ciphertext.size())) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Failed to write encrypted envelope file: " << enc_path);
      return false;
    }

    const std::string serialized = SerializeOhosEnvelope(rec);
    auto attrs = Query();
    attrs.push_back(Bytes(ASSET_TAG_ALIAS, alias));
    attrs.push_back(Bytes(ASSET_TAG_SECRET, serialized));
    attrs.push_back(Number(ASSET_TAG_ACCESSIBILITY, asset_acc));
    attrs.push_back(Number(ASSET_TAG_CONFLICT_RESOLUTION, ASSET_CONFLICT_OVERWRITE));
    const auto status = OH_Asset_Add(attrs.data(), attrs.size());
    if (status != ASSET_SUCCESS) {
      unlink(enc_path.c_str());
      NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Add (envelope) failed, status=" << status);
      return false;
    }
    if (previous_envelope) {
      unlink(EnvelopeFilePath(previous_envelope->file_id).c_str());
    }
    return true;
  }

  SecureReadResult Read(const std::string& key) const {
    if (!ValidKey(key)) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }
    const std::string alias = prefix_ + key;
    auto query = Query();
    query.push_back(Bytes(ASSET_TAG_ALIAS, alias));
    query.push_back(Number(ASSET_TAG_RETURN_TYPE, ASSET_RETURN_ALL));
    AssetResults result;
    const auto status = OH_Asset_Query(query.data(), query.size(), &result.value);
    if (status != ASSET_SUCCESS) {
      if (status != ASSET_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Query failed, status=" << status);
      }
      return {MapAssetError(status), {}};
    }
    if (result.value.count != 1) {
      return {SecureStorageStatus::IoError, {}};
    }
    const auto secret = AssetBlob(result.value.results[0], ASSET_TAG_SECRET);
    if (!secret || secret->empty()) {
      return {SecureStorageStatus::AccessDenied, {}};
    }

    // Legacy / fast-path 0x00 and 0x01 records.
    std::string direct_value;
    if (ParseOhosDirectSecret(*secret, direct_value)) {
      return {SecureStorageStatus::Ok, std::move(direct_value)};
    }

    // 0x02 HUKS AES-256-GCM envelope.
    OhosEnvelopeRecord rec;
    if (!ParseOhosEnvelope(*secret, rec)) {
      return {SecureStorageStatus::AccessDenied, {}};
    }
    std::vector<uint8_t> ciphertext;
    bool missing = false;
    const std::string enc_path = EnvelopeFilePath(rec.file_id);
    if (!ReadFileExact(enc_path, rec.ciphertext_len, ciphertext, missing)) {
      return {missing ? SecureStorageStatus::IoError : SecureStorageStatus::AccessDenied, {}};
    }
    if (Sha256(ciphertext.data(), ciphertext.size()) != rec.ciphertext_sha256) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Envelope ciphertext SHA-256 mismatch for key=" << key);
      return {SecureStorageStatus::AccessDenied, {}};
    }
    std::string plaintext;
    const SecureStorageStatus dec_status =
        HuksAesGcmDecrypt(huks_alias_, rec.iv, rec.tag, BuildAad(scope_, key), ciphertext, plaintext);
    if (dec_status != SecureStorageStatus::Ok) {
      return {dec_status, {}};
    }
    return {SecureStorageStatus::Ok, std::move(plaintext)};
  }

  bool Remove(const std::string& key) {
    if (!ValidKey(key)) {
      return false;
    }
    const auto previous_envelope = LookupExistingEnvelope(key);
    const std::string alias = prefix_ + key;
    auto query = Query();
    query.push_back(Bytes(ASSET_TAG_ALIAS, alias));
    const auto result = OH_Asset_Remove(query.data(), query.size());
    if (result != ASSET_SUCCESS) {
      if (result != ASSET_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Remove failed, status=" << result);
      }
      return false;
    }
    if (previous_envelope) {
      unlink(EnvelopeFilePath(previous_envelope->file_id).c_str());
    }
    return true;
  }

  bool Clear() {
    if (!ValidScope()) {
      return false;
    }
    auto query = Query();
    const auto result = OH_Asset_Remove(query.data(), query.size());
    if (result != ASSET_SUCCESS && result != ASSET_NOT_FOUND) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Remove (Clear) failed, status=" << result);
      return false;
    }
    // Clean up all ciphertext files belonging to this scope.
    const std::string scope_dir = ScopeEnvelopeDir();
    if (DIR* dir = opendir(scope_dir.c_str())) {
      while (struct dirent* entry = readdir(dir)) {
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) {
          continue;
        }
        const std::string child = scope_dir + "/" + entry->d_name;
        unlink(child.c_str());
      }
      closedir(dir);
      rmdir(scope_dir.c_str());
    }
    return true;
  }

  std::vector<std::string> GetKeys() const {
    if (!ValidScope()) {
      return {};
    }
    auto query = Query();
    query.push_back(Number(ASSET_TAG_RETURN_TYPE, ASSET_RETURN_ATTRIBUTES));
    AssetResults result;
    const auto status = OH_Asset_Query(query.data(), query.size(), &result.value);
    if (status != ASSET_SUCCESS) {
      if (status != ASSET_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "OH_Asset_Query (GetKeys) failed, status=" << status);
      }
      return {};
    }
    std::vector<std::string> keys;
    for (uint32_t i = 0; i < result.value.count; ++i) {
      auto alias = AssetBlob(result.value.results[i], ASSET_TAG_ALIAS);
      if (alias && alias->compare(0, prefix_.size(), prefix_) == 0) {
        keys.push_back(alias->substr(prefix_.size()));
      }
    }
    std::sort(keys.begin(), keys.end());
    return keys;
  }

  bool Contains(const std::string& key) const {
    if (!ValidKey(key)) {
      return false;
    }
    const std::string alias = prefix_ + key;
    auto query = Query();
    query.push_back(Bytes(ASSET_TAG_ALIAS, alias));
    query.push_back(Number(ASSET_TAG_RETURN_TYPE, ASSET_RETURN_ATTRIBUTES));
    AssetResults result;
    return OH_Asset_Query(query.data(), query.size(), &result.value) == ASSET_SUCCESS &&
           result.value.count == 1;
  }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> values;
    for (const auto& key : GetKeys()) {
      auto res = Read(key);
      if (res.status == SecureStorageStatus::Ok) {
        values.emplace(key, std::move(res.value));
      }
    }
    return values;
  }

  std::string scope_;
  std::string prefix_;
  std::string scope_hash_;
  std::string huks_alias_;
  mutable std::mutex mutex_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  const std::string scope = "nativeapi.secure.v1:capability-probe";
  Asset_Attr query[] = {Bytes(ASSET_TAG_DATA_LABEL_CRITICAL_1, scope),
                        Number(ASSET_TAG_RETURN_TYPE, ASSET_RETURN_ATTRIBUTES)};
  AssetResults result;
  const auto status = OH_Asset_Query(query, 2, &result.value);
  return status == ASSET_SUCCESS || status == ASSET_NOT_FOUND;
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
  return pimpl_->scope_;
}

}  // namespace nativeapi
