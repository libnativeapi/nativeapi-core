#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "../shared/secure_storage_common.h"
#include "android_runtime.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

using namespace secure_storage_detail;

constexpr int kAndroidModePrivate = 0;
constexpr int kCipherEncryptMode = 1;
constexpr int kCipherDecryptMode = 2;
constexpr int kKeyPurposeEncrypt = 1;
constexpr int kKeyPurposeDecrypt = 2;
constexpr int kGcmTagBits = 128;

// RAII JNI local reference frame so no helper or top-level method leaks local
// references into the caller's frame (preventing ART's 512-ref table overflow).
class ScopedLocalFrame {
 public:
  ScopedLocalFrame(JNIEnv* env, jint capacity) : env_(env) {
    if (env_ && env_->PushLocalFrame(capacity) == JNI_OK) {
      active_ = true;
    } else if (env_) {
      android::ClearException(env_);
    }
  }

  ~ScopedLocalFrame() {
    if (active_) {
      env_->PopLocalFrame(nullptr);
    }
  }

  ScopedLocalFrame(const ScopedLocalFrame&) = delete;
  ScopedLocalFrame& operator=(const ScopedLocalFrame&) = delete;

  explicit operator bool() const { return active_; }

  // Pops the frame while promoting a single local reference into the parent frame.
  jobject PopReturning(jobject result) {
    if (!active_) {
      return nullptr;
    }
    active_ = false;
    return env_->PopLocalFrame(result);
  }

 private:
  JNIEnv* env_ = nullptr;
  bool active_ = false;
};

bool IsDeviceOnly(SecureStorageAccessibility accessibility) {
  return accessibility == SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly ||
         accessibility == SecureStorageAccessibility::WhenUnlockedThisDeviceOnly;
}

uint8_t KeyVariantFor(SecureStorageAccessibility accessibility) {
  return (accessibility == SecureStorageAccessibility::WhenUnlocked ||
          accessibility == SecureStorageAccessibility::WhenUnlockedThisDeviceOnly)
             ? 1
             : 0;
}

std::string DescribeThrowableClass(JNIEnv* env, jthrowable ex) {
  if (!env || !ex) {
    return {};
  }
  ScopedLocalFrame frame(env, 16);
  if (!frame) {
    return {};
  }
  jclass ex_cls = env->GetObjectClass(ex);
  if (android::ClearException(env) || !ex_cls) {
    return {};
  }
  jclass cls_cls = env->GetObjectClass(ex_cls);
  if (android::ClearException(env) || !cls_cls) {
    return {};
  }
  jmethodID get_name = env->GetMethodID(cls_cls, "getName", "()Ljava/lang/String;");
  if (android::ClearException(env) || !get_name) {
    return {};
  }
  auto jname = static_cast<jstring>(env->CallObjectMethod(ex_cls, get_name));
  if (android::ClearException(env) || !jname) {
    return {};
  }
  return android::FromJavaString(env, jname);
}

SecureStorageStatus ClassifyThrowableName(const std::string& name) {
  if (name.find("UserNotAuthenticatedException") != std::string::npos ||
      name.find("KeyStoreConnectException") != std::string::npos) {
    return SecureStorageStatus::DeviceLocked;
  }
  if (name.find("KeyPermanentlyInvalidatedException") != std::string::npos ||
      name.find("AEADBadTagException") != std::string::npos ||
      name.find("BadPaddingException") != std::string::npos ||
      name.find("UnrecoverableKeyException") != std::string::npos ||
      name.find("UnrecoverableEntryException") != std::string::npos ||
      name.find("InvalidKeyException") != std::string::npos ||
      name.find("SecurityException") != std::string::npos) {
    return SecureStorageStatus::AccessDenied;
  }
  if (name.find("IllegalArgumentException") != std::string::npos) {
    return SecureStorageStatus::InvalidArgument;
  }
  return SecureStorageStatus::IoError;
}

// Clears any pending JNI exception and maps it (checking both the throwable and its cause)
// to SecureStorageStatus. Returns Ok if no exception was pending.
SecureStorageStatus ConsumeExceptionStatus(JNIEnv* env, const char* context) {
  if (!env || !env->ExceptionCheck()) {
    return SecureStorageStatus::Ok;
  }
  jthrowable ex = env->ExceptionOccurred();
  env->ExceptionClear();
  if (!ex) {
    return SecureStorageStatus::IoError;
  }
  const std::string primary = DescribeThrowableClass(env, ex);
  SecureStorageStatus status = ClassifyThrowableName(primary);
  if (status == SecureStorageStatus::IoError) {
    ScopedLocalFrame frame(env, 16);
    if (frame) {
      jclass ex_cls = env->GetObjectClass(ex);
      if (!android::ClearException(env) && ex_cls) {
        jmethodID get_cause = env->GetMethodID(ex_cls, "getCause", "()Ljava/lang/Throwable;");
        if (!android::ClearException(env) && get_cause) {
          auto cause = static_cast<jthrowable>(env->CallObjectMethod(ex, get_cause));
          if (!android::ClearException(env) && cause) {
            const std::string cause_name = DescribeThrowableClass(env, cause);
            status = ClassifyThrowableName(cause_name);
          }
        }
      }
    }
  }
  env->DeleteLocalRef(ex);
  NATIVEAPI_LOG_ERROR("SecureStorage",
                      "Android JNI exception in " << context << ": " << primary);
  return status;
}

int GetApiLevel(JNIEnv* env) {
  ScopedLocalFrame frame(env, 8);
  if (!frame) {
    return 0;
  }
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !cls) {
    return 0;
  }
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  if (android::ClearException(env) || !field) {
    return 0;
  }
  const int level = env->GetStaticIntField(cls, field);
  if (android::ClearException(env)) {
    return 0;
  }
  return level;
}

jbyteArray StringToJByteArray(JNIEnv* env, const std::string& data) {
  jbyteArray arr = env->NewByteArray(static_cast<jsize>(data.size()));
  if (android::ClearException(env) || !arr) {
    return nullptr;
  }
  if (!data.empty()) {
    env->SetByteArrayRegion(arr, 0, static_cast<jsize>(data.size()),
                            reinterpret_cast<const jbyte*>(data.data()));
    if (android::ClearException(env)) {
      env->DeleteLocalRef(arr);
      return nullptr;
    }
  }
  return arr;
}

jbyteArray VectorToJByteArray(JNIEnv* env, const std::vector<uint8_t>& data) {
  jbyteArray arr = env->NewByteArray(static_cast<jsize>(data.size()));
  if (android::ClearException(env) || !arr) {
    return nullptr;
  }
  if (!data.empty()) {
    env->SetByteArrayRegion(arr, 0, static_cast<jsize>(data.size()),
                            reinterpret_cast<const jbyte*>(data.data()));
    if (android::ClearException(env)) {
      env->DeleteLocalRef(arr);
      return nullptr;
    }
  }
  return arr;
}

bool JByteArrayToVector(JNIEnv* env, jbyteArray arr, std::vector<uint8_t>& out) {
  out.clear();
  if (!arr) {
    return false;
  }
  const jsize len = env->GetArrayLength(arr);
  if (android::ClearException(env) || len < 0) {
    return false;
  }
  out.resize(static_cast<size_t>(len));
  if (len > 0) {
    env->GetByteArrayRegion(arr, 0, len, reinterpret_cast<jbyte*>(out.data()));
    if (android::ClearException(env)) {
      out.clear();
      return false;
    }
  }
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
  return mkdir(path.c_str(), 0700) == 0 || errno == EEXIST;
}

bool WriteFileAtomically(const std::string& path, const std::string& content) {
  static std::atomic<uint64_t> counter{0};
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
  const std::string tmp =
      path + ".tmp." + std::to_string(static_cast<long>(getpid())) + "." + std::to_string(seq);
  const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) {
    return false;
  }
  size_t written = 0;
  while (written < content.size()) {
    const ssize_t n = write(fd, content.data() + written, content.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      close(fd);
      unlink(tmp.c_str());
      return false;
    }
    written += static_cast<size_t>(n);
  }
  if (fsync(fd) != 0 || close(fd) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  if (rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

bool ReadFileAll(const std::string& path, std::string& out, bool& out_missing) {
  out.clear();
  out_missing = false;
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    out_missing = (errno == ENOENT);
    return false;
  }
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
      static_cast<uint64_t>(st.st_size) > 262144u) {
    close(fd);
    return false;
  }
  out.resize(static_cast<size_t>(st.st_size));
  size_t offset = 0;
  while (offset < out.size()) {
    const ssize_t n = read(fd, out.data() + offset, out.size() - offset);
    if (n < 0) {
      if (errno == EINTR) continue;
      close(fd);
      out.clear();
      return false;
    }
    if (n == 0) {
      break;
    }
    offset += static_cast<size_t>(n);
  }
  close(fd);
  out.resize(offset);
  return true;
}

jobject LoadAndroidKeyStore(JNIEnv* env, SecureStorageStatus& out_status) {
  out_status = SecureStorageStatus::Ok;
  ScopedLocalFrame frame(env, 16);
  if (!frame) {
    out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  jclass ks_cls = env->FindClass("java/security/KeyStore");
  if ((out_status = ConsumeExceptionStatus(env, "FindClass(KeyStore)")) != SecureStorageStatus::Ok ||
      !ks_cls) {
    return nullptr;
  }
  jmethodID get_inst = env->GetStaticMethodID(ks_cls, "getInstance",
                                              "(Ljava/lang/String;)Ljava/security/KeyStore;");
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.getInstance.mid")) !=
          SecureStorageStatus::Ok ||
      !get_inst) {
    return nullptr;
  }
  jmethodID load_mid =
      env->GetMethodID(ks_cls, "load", "(Ljava/security/KeyStore$LoadStoreParameter;)V");
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.load.mid")) != SecureStorageStatus::Ok ||
      !load_mid) {
    return nullptr;
  }
  jstring provider = android::ToJavaString(env, "AndroidKeyStore");
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(AndroidKeyStore)")) !=
          SecureStorageStatus::Ok ||
      !provider) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  jobject ks = env->CallStaticObjectMethod(ks_cls, get_inst, provider);
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.getInstance")) != SecureStorageStatus::Ok ||
      !ks) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  env->CallVoidMethod(ks, load_mid, nullptr);
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.load")) != SecureStorageStatus::Ok) {
    return nullptr;
  }
  return frame.PopReturning(ks);
}

std::string GetNoBackupBaseDir(JNIEnv* env);

// AndroidKeyStore replaces an existing key when generating the same alias.
// Use one stable app-private lock across instances and processes, only on misses.
class KeyCreationLock {
 public:
  KeyCreationLock() = default;
  KeyCreationLock(const KeyCreationLock&) = delete;
  KeyCreationLock& operator=(const KeyCreationLock&) = delete;
  ~KeyCreationLock() {
    if (fd_ >= 0)
      close(fd_);
  }

  bool Acquire(JNIEnv* env) {
    const auto dir = GetNoBackupBaseDir(env);
    if (dir.empty())
      return false;
    fd_ = open((dir + "/nativeapi_secstore.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd_ < 0)
      return false;
    while (flock(fd_, LOCK_EX) != 0) {
      if (errno != EINTR)
        return false;
    }
    return true;
  }

 private:
  int fd_ = -1;
};

jobject AcquireOrCreateSecretKey(JNIEnv* env,
                                 const std::string& alias,
                                 bool require_unlocked_device,
                                 bool create_if_missing,
                                 SecureStorageStatus& out_status) {
  out_status = SecureStorageStatus::Ok;
  ScopedLocalFrame frame(env, 32);
  if (!frame) {
    out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jobject ks = LoadAndroidKeyStore(env, out_status);
  if (!ks) {
    return nullptr;
  }
  jclass ks_cls = env->GetObjectClass(ks);
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.getClass")) != SecureStorageStatus::Ok ||
      !ks_cls) {
    return nullptr;
  }
  jmethodID contains_mid = env->GetMethodID(ks_cls, "containsAlias", "(Ljava/lang/String;)Z");
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.containsAlias.mid")) !=
          SecureStorageStatus::Ok ||
      !contains_mid) {
    return nullptr;
  }
  jmethodID get_key_mid =
      env->GetMethodID(ks_cls, "getKey", "(Ljava/lang/String;[C)Ljava/security/Key;");
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.getKey.mid")) !=
          SecureStorageStatus::Ok ||
      !get_key_mid) {
    return nullptr;
  }

  jstring j_alias = android::ToJavaString(env, alias);
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(alias)")) !=
          SecureStorageStatus::Ok ||
      !j_alias) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jboolean exists = env->CallBooleanMethod(ks, contains_mid, j_alias);
  if ((out_status = ConsumeExceptionStatus(env, "KeyStore.containsAlias")) !=
      SecureStorageStatus::Ok) {
    return nullptr;
  }

  KeyCreationLock creation_lock;
  if (!exists && create_if_missing) {
    if (!creation_lock.Acquire(env)) {
      out_status = SecureStorageStatus::IoError;
      return nullptr;
    }
    // Another caller may have completed generation while we waited.
    exists = env->CallBooleanMethod(ks, contains_mid, j_alias);
    if ((out_status = ConsumeExceptionStatus(env, "KeyStore.containsAlias")) !=
        SecureStorageStatus::Ok) {
      return nullptr;
    }
  }

  if (exists == JNI_TRUE) {
    jobject key = env->CallObjectMethod(ks, get_key_mid, j_alias, nullptr);
    if ((out_status = ConsumeExceptionStatus(env, "KeyStore.getKey")) != SecureStorageStatus::Ok) {
      return nullptr;
    }
    if (!key) {
      out_status = SecureStorageStatus::AccessDenied;
      return nullptr;
    }
    return frame.PopReturning(key);
  }

  if (!create_if_missing) {
    out_status = SecureStorageStatus::AccessDenied;
    return nullptr;
  }

  // Generate a new hardware-backed 256-bit AES/GCM/NoPadding SecretKey in AndroidKeyStore.
  jclass kg_cls = env->FindClass("javax/crypto/KeyGenerator");
  if ((out_status = ConsumeExceptionStatus(env, "FindClass(KeyGenerator)")) !=
          SecureStorageStatus::Ok ||
      !kg_cls) {
    return nullptr;
  }
  jclass builder_cls = env->FindClass("android/security/keystore/KeyGenParameterSpec$Builder");
  if ((out_status = ConsumeExceptionStatus(env, "FindClass(KeyGenParameterSpec$Builder)")) !=
          SecureStorageStatus::Ok ||
      !builder_cls) {
    return nullptr;
  }
  jclass str_cls = env->FindClass("java/lang/String");
  if ((out_status = ConsumeExceptionStatus(env, "FindClass(String)")) != SecureStorageStatus::Ok ||
      !str_cls) {
    return nullptr;
  }

  jmethodID builder_ctor = env->GetMethodID(builder_cls, "<init>", "(Ljava/lang/String;I)V");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.ctor.mid")) != SecureStorageStatus::Ok ||
      !builder_ctor) {
    return nullptr;
  }
  jmethodID set_block_modes = env->GetMethodID(
      builder_cls, "setBlockModes",
      "([Ljava/lang/String;)Landroid/security/keystore/KeyGenParameterSpec$Builder;");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setBlockModes.mid")) !=
          SecureStorageStatus::Ok ||
      !set_block_modes) {
    return nullptr;
  }
  jmethodID set_paddings = env->GetMethodID(
      builder_cls, "setEncryptionPaddings",
      "([Ljava/lang/String;)Landroid/security/keystore/KeyGenParameterSpec$Builder;");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setEncryptionPaddings.mid")) !=
          SecureStorageStatus::Ok ||
      !set_paddings) {
    return nullptr;
  }
  jmethodID set_key_size = env->GetMethodID(
      builder_cls, "setKeySize",
      "(I)Landroid/security/keystore/KeyGenParameterSpec$Builder;");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setKeySize.mid")) !=
          SecureStorageStatus::Ok ||
      !set_key_size) {
    return nullptr;
  }
  jmethodID set_rand = env->GetMethodID(
      builder_cls, "setRandomizedEncryptionRequired",
      "(Z)Landroid/security/keystore/KeyGenParameterSpec$Builder;");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setRandomizedEncryptionRequired.mid")) !=
          SecureStorageStatus::Ok ||
      !set_rand) {
    return nullptr;
  }
  jmethodID build_mid =
      env->GetMethodID(builder_cls, "build", "()Landroid/security/keystore/KeyGenParameterSpec;");
  if ((out_status = ConsumeExceptionStatus(env, "Builder.build.mid")) != SecureStorageStatus::Ok ||
      !build_mid) {
    return nullptr;
  }

  jobject builder = env->NewObject(builder_cls, builder_ctor, j_alias,
                                   static_cast<jint>(kKeyPurposeEncrypt | kKeyPurposeDecrypt));
  if ((out_status = ConsumeExceptionStatus(env, "Builder.<init>")) != SecureStorageStatus::Ok ||
      !builder) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jstring j_gcm = android::ToJavaString(env, "GCM");
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(GCM)")) != SecureStorageStatus::Ok ||
      !j_gcm) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  jobjectArray modes = env->NewObjectArray(1, str_cls, j_gcm);
  if ((out_status = ConsumeExceptionStatus(env, "NewObjectArray(modes)")) !=
          SecureStorageStatus::Ok ||
      !modes) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jstring j_nopad = android::ToJavaString(env, "NoPadding");
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(NoPadding)")) !=
          SecureStorageStatus::Ok ||
      !j_nopad) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  jobjectArray paddings = env->NewObjectArray(1, str_cls, j_nopad);
  if ((out_status = ConsumeExceptionStatus(env, "NewObjectArray(paddings)")) !=
          SecureStorageStatus::Ok ||
      !paddings) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  env->CallObjectMethod(builder, set_block_modes, modes);
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setBlockModes")) !=
      SecureStorageStatus::Ok) {
    return nullptr;
  }
  env->CallObjectMethod(builder, set_paddings, paddings);
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setEncryptionPaddings")) !=
      SecureStorageStatus::Ok) {
    return nullptr;
  }
  env->CallObjectMethod(builder, set_key_size, static_cast<jint>(256));
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setKeySize")) != SecureStorageStatus::Ok) {
    return nullptr;
  }
  env->CallObjectMethod(builder, set_rand, JNI_TRUE);
  if ((out_status = ConsumeExceptionStatus(env, "Builder.setRandomizedEncryptionRequired")) !=
      SecureStorageStatus::Ok) {
    return nullptr;
  }

  if (require_unlocked_device && GetApiLevel(env) >= 28) {
    jmethodID set_unlocked = env->GetMethodID(
        builder_cls, "setUnlockedDeviceRequired",
        "(Z)Landroid/security/keystore/KeyGenParameterSpec$Builder;");
    if (!android::ClearException(env) && set_unlocked) {
      env->CallObjectMethod(builder, set_unlocked, JNI_TRUE);
      if ((out_status = ConsumeExceptionStatus(env, "Builder.setUnlockedDeviceRequired")) !=
          SecureStorageStatus::Ok) {
        return nullptr;
      }
    }
  }

  jobject spec = env->CallObjectMethod(builder, build_mid);
  if ((out_status = ConsumeExceptionStatus(env, "Builder.build")) != SecureStorageStatus::Ok ||
      !spec) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jmethodID kg_get_inst = env->GetStaticMethodID(
      kg_cls, "getInstance",
      "(Ljava/lang/String;Ljava/lang/String;)Ljavax/crypto/KeyGenerator;");
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.getInstance.mid")) !=
          SecureStorageStatus::Ok ||
      !kg_get_inst) {
    return nullptr;
  }
  jmethodID kg_init =
      env->GetMethodID(kg_cls, "init", "(Ljava/security/spec/AlgorithmParameterSpec;)V");
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.init.mid")) !=
          SecureStorageStatus::Ok ||
      !kg_init) {
    return nullptr;
  }
  jmethodID kg_gen = env->GetMethodID(kg_cls, "generateKey", "()Ljavax/crypto/SecretKey;");
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.generateKey.mid")) !=
          SecureStorageStatus::Ok ||
      !kg_gen) {
    return nullptr;
  }

  jstring j_aes = android::ToJavaString(env, "AES");
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(AES)")) != SecureStorageStatus::Ok ||
      !j_aes) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  jstring j_provider = android::ToJavaString(env, "AndroidKeyStore");
  if ((out_status = ConsumeExceptionStatus(env, "ToJavaString(AndroidKeyStore)")) !=
          SecureStorageStatus::Ok ||
      !j_provider) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }

  jobject kg = env->CallStaticObjectMethod(kg_cls, kg_get_inst, j_aes, j_provider);
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.getInstance")) !=
          SecureStorageStatus::Ok ||
      !kg) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  env->CallVoidMethod(kg, kg_init, spec);
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.init")) != SecureStorageStatus::Ok) {
    return nullptr;
  }
  jobject key = env->CallObjectMethod(kg, kg_gen);
  if ((out_status = ConsumeExceptionStatus(env, "KeyGenerator.generateKey")) !=
          SecureStorageStatus::Ok ||
      !key) {
    if (out_status == SecureStorageStatus::Ok) out_status = SecureStorageStatus::IoError;
    return nullptr;
  }
  return frame.PopReturning(key);
}

bool EncryptWithKeystore(JNIEnv* env,
                         const std::string& alias,
                         uint8_t key_variant,
                         const std::string& aad,
                         const std::string& plaintext,
                         AndroidCipherRecord& out_rec) {
  ScopedLocalFrame frame(env, 32);
  if (!frame) {
    return false;
  }
  SecureStorageStatus status = SecureStorageStatus::Ok;
  jobject key = AcquireOrCreateSecretKey(env, alias, key_variant == 1, true, status);
  if (!key || status != SecureStorageStatus::Ok) {
    return false;
  }

  jclass cipher_cls = env->FindClass("javax/crypto/Cipher");
  if (ConsumeExceptionStatus(env, "FindClass(Cipher)") != SecureStorageStatus::Ok || !cipher_cls) {
    return false;
  }
  jmethodID get_inst =
      env->GetStaticMethodID(cipher_cls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;");
  if (ConsumeExceptionStatus(env, "Cipher.getInstance.mid") != SecureStorageStatus::Ok ||
      !get_inst) {
    return false;
  }
  jmethodID init_mid = env->GetMethodID(cipher_cls, "init", "(ILjava/security/Key;)V");
  if (ConsumeExceptionStatus(env, "Cipher.init.mid") != SecureStorageStatus::Ok || !init_mid) {
    return false;
  }
  jmethodID update_aad_mid = env->GetMethodID(cipher_cls, "updateAAD", "([B)V");
  if (ConsumeExceptionStatus(env, "Cipher.updateAAD.mid") != SecureStorageStatus::Ok ||
      !update_aad_mid) {
    return false;
  }
  jmethodID do_final_mid = env->GetMethodID(cipher_cls, "doFinal", "([B)[B");
  if (ConsumeExceptionStatus(env, "Cipher.doFinal.mid") != SecureStorageStatus::Ok ||
      !do_final_mid) {
    return false;
  }
  jmethodID get_iv_mid = env->GetMethodID(cipher_cls, "getIV", "()[B");
  if (ConsumeExceptionStatus(env, "Cipher.getIV.mid") != SecureStorageStatus::Ok || !get_iv_mid) {
    return false;
  }

  jstring j_transform = android::ToJavaString(env, "AES/GCM/NoPadding");
  if (ConsumeExceptionStatus(env, "ToJavaString(AES/GCM/NoPadding)") != SecureStorageStatus::Ok ||
      !j_transform) {
    return false;
  }
  jobject cipher = env->CallStaticObjectMethod(cipher_cls, get_inst, j_transform);
  if (ConsumeExceptionStatus(env, "Cipher.getInstance") != SecureStorageStatus::Ok || !cipher) {
    return false;
  }
  env->CallVoidMethod(cipher, init_mid, static_cast<jint>(kCipherEncryptMode), key);
  if (ConsumeExceptionStatus(env, "Cipher.init(ENCRYPT)") != SecureStorageStatus::Ok) {
    return false;
  }
  jbyteArray aad_arr = StringToJByteArray(env, aad);
  if (!aad_arr) {
    return false;
  }
  jbyteArray plain_arr = StringToJByteArray(env, plaintext);
  if (!plain_arr) {
    return false;
  }
  env->CallVoidMethod(cipher, update_aad_mid, aad_arr);
  if (ConsumeExceptionStatus(env, "Cipher.updateAAD") != SecureStorageStatus::Ok) {
    return false;
  }
  auto ct_arr = static_cast<jbyteArray>(env->CallObjectMethod(cipher, do_final_mid, plain_arr));
  if (ConsumeExceptionStatus(env, "Cipher.doFinal(ENCRYPT)") != SecureStorageStatus::Ok ||
      !ct_arr) {
    return false;
  }
  auto iv_arr = static_cast<jbyteArray>(env->CallObjectMethod(cipher, get_iv_mid));
  if (ConsumeExceptionStatus(env, "Cipher.getIV") != SecureStorageStatus::Ok || !iv_arr) {
    return false;
  }

  out_rec.key_variant = key_variant;
  return JByteArrayToVector(env, iv_arr, out_rec.iv) &&
         JByteArrayToVector(env, ct_arr, out_rec.ciphertext_and_tag) && !out_rec.iv.empty();
}

SecureReadResult DecryptWithKeystore(JNIEnv* env,
                                     const std::string& alias,
                                     const std::string& aad,
                                     const AndroidCipherRecord& rec) {
  ScopedLocalFrame frame(env, 32);
  if (!frame) {
    return {SecureStorageStatus::IoError, {}};
  }
  SecureStorageStatus status = SecureStorageStatus::Ok;
  jobject key = AcquireOrCreateSecretKey(env, alias, rec.key_variant == 1, false, status);
  if (!key || status != SecureStorageStatus::Ok) {
    return {status == SecureStorageStatus::Ok ? SecureStorageStatus::AccessDenied : status, {}};
  }

  jclass cipher_cls = env->FindClass("javax/crypto/Cipher");
  if ((status = ConsumeExceptionStatus(env, "FindClass(Cipher)")) != SecureStorageStatus::Ok ||
      !cipher_cls) {
    return {status, {}};
  }
  jclass gcm_cls = env->FindClass("javax/crypto/spec/GCMParameterSpec");
  if ((status = ConsumeExceptionStatus(env, "FindClass(GCMParameterSpec)")) !=
          SecureStorageStatus::Ok ||
      !gcm_cls) {
    return {status, {}};
  }

  jmethodID get_inst =
      env->GetStaticMethodID(cipher_cls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;");
  if ((status = ConsumeExceptionStatus(env, "Cipher.getInstance.mid")) != SecureStorageStatus::Ok ||
      !get_inst) {
    return {status, {}};
  }
  jmethodID init_mid = env->GetMethodID(
      cipher_cls, "init", "(ILjava/security/Key;Ljava/security/spec/AlgorithmParameterSpec;)V");
  if ((status = ConsumeExceptionStatus(env, "Cipher.init.mid")) != SecureStorageStatus::Ok ||
      !init_mid) {
    return {status, {}};
  }
  jmethodID update_aad_mid = env->GetMethodID(cipher_cls, "updateAAD", "([B)V");
  if ((status = ConsumeExceptionStatus(env, "Cipher.updateAAD.mid")) != SecureStorageStatus::Ok ||
      !update_aad_mid) {
    return {status, {}};
  }
  jmethodID do_final_mid = env->GetMethodID(cipher_cls, "doFinal", "([B)[B");
  if ((status = ConsumeExceptionStatus(env, "Cipher.doFinal.mid")) != SecureStorageStatus::Ok ||
      !do_final_mid) {
    return {status, {}};
  }
  jmethodID gcm_ctor = env->GetMethodID(gcm_cls, "<init>", "(I[B)V");
  if ((status = ConsumeExceptionStatus(env, "GCMParameterSpec.ctor.mid")) !=
          SecureStorageStatus::Ok ||
      !gcm_ctor) {
    return {status, {}};
  }

  jbyteArray iv_arr = VectorToJByteArray(env, rec.iv);
  if (!iv_arr) {
    return {SecureStorageStatus::IoError, {}};
  }
  jbyteArray ct_arr = VectorToJByteArray(env, rec.ciphertext_and_tag);
  if (!ct_arr) {
    return {SecureStorageStatus::IoError, {}};
  }
  jbyteArray aad_arr = StringToJByteArray(env, aad);
  if (!aad_arr) {
    return {SecureStorageStatus::IoError, {}};
  }

  jobject gcm_spec = env->NewObject(gcm_cls, gcm_ctor, static_cast<jint>(kGcmTagBits), iv_arr);
  if ((status = ConsumeExceptionStatus(env, "GCMParameterSpec.<init>")) !=
          SecureStorageStatus::Ok ||
      !gcm_spec) {
    return {status == SecureStorageStatus::Ok ? SecureStorageStatus::IoError : status, {}};
  }

  jstring j_transform = android::ToJavaString(env, "AES/GCM/NoPadding");
  if ((status = ConsumeExceptionStatus(env, "ToJavaString(AES/GCM/NoPadding)")) !=
          SecureStorageStatus::Ok ||
      !j_transform) {
    return {status == SecureStorageStatus::Ok ? SecureStorageStatus::IoError : status, {}};
  }
  jobject cipher = env->CallStaticObjectMethod(cipher_cls, get_inst, j_transform);
  if ((status = ConsumeExceptionStatus(env, "Cipher.getInstance")) != SecureStorageStatus::Ok ||
      !cipher) {
    return {status == SecureStorageStatus::Ok ? SecureStorageStatus::IoError : status, {}};
  }

  env->CallVoidMethod(cipher, init_mid, static_cast<jint>(kCipherDecryptMode), key, gcm_spec);
  if ((status = ConsumeExceptionStatus(env, "Cipher.init(DECRYPT)")) != SecureStorageStatus::Ok) {
    return {status, {}};
  }

  env->CallVoidMethod(cipher, update_aad_mid, aad_arr);
  if ((status = ConsumeExceptionStatus(env, "Cipher.updateAAD(DECRYPT)")) !=
      SecureStorageStatus::Ok) {
    return {status, {}};
  }

  auto plain_arr = static_cast<jbyteArray>(env->CallObjectMethod(cipher, do_final_mid, ct_arr));
  if ((status = ConsumeExceptionStatus(env, "Cipher.doFinal(DECRYPT)")) !=
          SecureStorageStatus::Ok ||
      !plain_arr) {
    return {status == SecureStorageStatus::Ok ? SecureStorageStatus::AccessDenied : status, {}};
  }

  std::vector<uint8_t> plain_bytes;
  if (!JByteArrayToVector(env, plain_arr, plain_bytes)) {
    return {SecureStorageStatus::IoError, {}};
  }
  return {SecureStorageStatus::Ok,
          std::string(reinterpret_cast<const char*>(plain_bytes.data()), plain_bytes.size())};
}

jobject GetSharedPreferences(JNIEnv* env, const std::string& prefs_name) {
  jobject ctx = android::ApplicationContext();
  if (!ctx) {
    return nullptr;
  }
  ScopedLocalFrame frame(env, 16);
  if (!frame) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(ctx);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_prefs = env->GetMethodID(
      ctx_cls, "getSharedPreferences",
      "(Ljava/lang/String;I)Landroid/content/SharedPreferences;");
  if (android::ClearException(env) || !get_prefs) {
    return nullptr;
  }
  jstring j_name = android::ToJavaString(env, prefs_name);
  if (android::ClearException(env) || !j_name) {
    return nullptr;
  }
  jobject prefs =
      env->CallObjectMethod(ctx, get_prefs, j_name, static_cast<jint>(kAndroidModePrivate));
  if (android::ClearException(env) || !prefs) {
    return nullptr;
  }
  return frame.PopReturning(prefs);
}

std::string GetNoBackupBaseDir(JNIEnv* env) {
  jobject ctx = android::ApplicationContext();
  if (!ctx) {
    return {};
  }
  ScopedLocalFrame frame(env, 16);
  if (!frame) {
    return {};
  }
  jclass ctx_cls = env->GetObjectClass(ctx);
  if (android::ClearException(env) || !ctx_cls) {
    return {};
  }
  jmethodID get_dir = env->GetMethodID(ctx_cls, "getNoBackupFilesDir", "()Ljava/io/File;");
  if (android::ClearException(env) || !get_dir) {
    return {};
  }
  jobject file = env->CallObjectMethod(ctx, get_dir);
  if (android::ClearException(env) || !file) {
    return {};
  }
  jclass file_cls = env->GetObjectClass(file);
  if (android::ClearException(env) || !file_cls) {
    return {};
  }
  jmethodID get_path = env->GetMethodID(file_cls, "getAbsolutePath", "()Ljava/lang/String;");
  if (android::ClearException(env) || !get_path) {
    return {};
  }
  auto jpath = static_cast<jstring>(env->CallObjectMethod(file, get_path));
  if (android::ClearException(env) || !jpath) {
    return {};
  }
  return android::FromJavaString(env, jpath);
}

std::string EncodePrefsKey(const std::string& key) {
  return "k_" + Base64Encode(key);
}

bool DecodePrefsKey(const std::string& encoded, std::string& out_key) {
  if (encoded.size() < 2 || encoded[0] != 'k' || encoded[1] != '_') {
    return false;
  }
  return Base64Decode(encoded.substr(2), out_key);
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(std::string scope)
      : scope_(std::move(scope)),
        scope_hash_(HexSha256(scope_)),
        prefs_name_("nativeapi_secstore_" + scope_hash_),
        alias_afu_("nativeapi.secstore.afu." + scope_hash_),
        alias_wu_("nativeapi.secstore.wu." + scope_hash_) {}

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    std::lock_guard<std::mutex> lock(mutex_);
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return accessibility_;
  }

  std::string AliasForVariant(uint8_t variant) const {
    return variant == 1 ? alias_wu_ : alias_afu_;
  }

  std::string NoBackupScopeDir(JNIEnv* env) const {
    const std::string base = GetNoBackupBaseDir(env);
    if (base.empty()) {
      return {};
    }
    return base + "/nativeapi_secstore/" + scope_hash_;
  }

  std::string NoBackupFilePath(JNIEnv* env, const std::string& key) const {
    const std::string dir = NoBackupScopeDir(env);
    if (dir.empty()) {
      return {};
    }
    return dir + "/" + HexSha256(key) + ".bin";
  }

  bool RemoveFromPrefs(JNIEnv* env, const std::string& key) const {
    ScopedLocalFrame frame(env, 16);
    if (!frame) {
      return false;
    }
    jobject prefs = GetSharedPreferences(env, prefs_name_);
    if (!prefs) {
      return false;
    }
    jclass prefs_cls = env->GetObjectClass(prefs);
    if (android::ClearException(env) || !prefs_cls) {
      return false;
    }
    jmethodID contains_mid = env->GetMethodID(prefs_cls, "contains", "(Ljava/lang/String;)Z");
    if (android::ClearException(env) || !contains_mid) {
      return false;
    }
    jmethodID edit_mid =
        env->GetMethodID(prefs_cls, "edit", "()Landroid/content/SharedPreferences$Editor;");
    if (android::ClearException(env) || !edit_mid) {
      return false;
    }
    jstring jkey = android::ToJavaString(env, EncodePrefsKey(key));
    if (android::ClearException(env) || !jkey) {
      return false;
    }
    const jboolean had = env->CallBooleanMethod(prefs, contains_mid, jkey);
    if (android::ClearException(env) || had != JNI_TRUE) {
      return false;
    }
    jobject editor = env->CallObjectMethod(prefs, edit_mid);
    if (android::ClearException(env) || !editor) {
      return false;
    }
    jclass ed_cls = env->GetObjectClass(editor);
    if (android::ClearException(env) || !ed_cls) {
      return false;
    }
    jmethodID rem_mid = env->GetMethodID(
        ed_cls, "remove", "(Ljava/lang/String;)Landroid/content/SharedPreferences$Editor;");
    if (android::ClearException(env) || !rem_mid) {
      return false;
    }
    jmethodID commit_mid = env->GetMethodID(ed_cls, "commit", "()Z");
    if (android::ClearException(env) || !commit_mid) {
      return false;
    }
    env->CallObjectMethod(editor, rem_mid, jkey);
    if (android::ClearException(env)) {
      return false;
    }
    const jboolean committed = env->CallBooleanMethod(editor, commit_mid);
    return !android::ClearException(env) && committed == JNI_TRUE;
  }

  bool WriteToPrefs(JNIEnv* env, const std::string& key, const std::string& cipher_b64) const {
    ScopedLocalFrame frame(env, 16);
    if (!frame) {
      return false;
    }
    jobject prefs = GetSharedPreferences(env, prefs_name_);
    if (!prefs) {
      return false;
    }
    jclass prefs_cls = env->GetObjectClass(prefs);
    if (android::ClearException(env) || !prefs_cls) {
      return false;
    }
    jmethodID edit_mid =
        env->GetMethodID(prefs_cls, "edit", "()Landroid/content/SharedPreferences$Editor;");
    if (android::ClearException(env) || !edit_mid) {
      return false;
    }
    jobject editor = env->CallObjectMethod(prefs, edit_mid);
    if (android::ClearException(env) || !editor) {
      return false;
    }
    jclass ed_cls = env->GetObjectClass(editor);
    if (android::ClearException(env) || !ed_cls) {
      return false;
    }
    jmethodID put_mid = env->GetMethodID(
        ed_cls, "putString",
        "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/SharedPreferences$Editor;");
    if (android::ClearException(env) || !put_mid) {
      return false;
    }
    jmethodID commit_mid = env->GetMethodID(ed_cls, "commit", "()Z");
    if (android::ClearException(env) || !commit_mid) {
      return false;
    }
    jstring jkey = android::ToJavaString(env, EncodePrefsKey(key));
    if (android::ClearException(env) || !jkey) {
      return false;
    }
    jstring jval = android::ToJavaString(env, cipher_b64);
    if (android::ClearException(env) || !jval) {
      return false;
    }
    env->CallObjectMethod(editor, put_mid, jkey, jval);
    if (android::ClearException(env)) {
      return false;
    }
    const jboolean committed = env->CallBooleanMethod(editor, commit_mid);
    return !android::ClearException(env) && committed == JNI_TRUE;
  }

  bool ReadFromPrefs(JNIEnv* env, const std::string& key, std::string& out_raw_record) const {
    ScopedLocalFrame frame(env, 16);
    if (!frame) {
      return false;
    }
    jobject prefs = GetSharedPreferences(env, prefs_name_);
    if (!prefs) {
      return false;
    }
    jclass prefs_cls = env->GetObjectClass(prefs);
    if (android::ClearException(env) || !prefs_cls) {
      return false;
    }
    jmethodID get_str = env->GetMethodID(prefs_cls, "getString",
                                         "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    if (android::ClearException(env) || !get_str) {
      return false;
    }
    jstring jkey = android::ToJavaString(env, EncodePrefsKey(key));
    if (android::ClearException(env) || !jkey) {
      return false;
    }
    auto jval = static_cast<jstring>(env->CallObjectMethod(prefs, get_str, jkey, nullptr));
    if (android::ClearException(env) || !jval) {
      return false;
    }
    const std::string b64 = android::FromJavaString(env, jval);
    return Base64Decode(b64, out_raw_record);
  }

  bool ReadFromNoBackup(JNIEnv* env,
                        const std::string& key,
                        std::string& out_raw_record,
                        bool& out_missing,
                        bool& out_corrupt) const {
    out_missing = true;
    out_corrupt = false;
    const std::string path = NoBackupFilePath(env, key);
    if (path.empty()) {
      return false;
    }
    std::string raw_file;
    if (!ReadFileAll(path, raw_file, out_missing)) {
      if (!out_missing) {
        out_corrupt = true;
      }
      return false;
    }
    std::string stored_key;
    if (!ParseAndroidNoBackupFile(raw_file, stored_key, out_raw_record) || stored_key != key) {
      out_corrupt = true;
      return false;
    }
    return true;
  }

  bool Set(const std::string& key, const std::string& value) {
    if (!IsValidScope(scope_) || !IsValidKey(key) || !IsValidValueSize(value.size())) {
      return false;
    }
    if (!SecureStorage::IsSupported()) {
      return false;
    }
    android::Environment env_scope;
    if (!env_scope) {
      return false;
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame || GetApiLevel(env) < 23) {
      return false;
    }

    const SecureStorageAccessibility acc = GetAccessibility();
    const uint8_t variant = KeyVariantFor(acc);
    AndroidCipherRecord rec;
    if (!EncryptWithKeystore(env, AliasForVariant(variant), variant, BuildAad(scope_, key), value,
                             rec)) {
      return false;
    }
    const std::string raw_record = SerializeAndroidCipherRecord(rec);

    if (IsDeviceOnly(acc)) {
      const std::string dir = NoBackupScopeDir(env);
      const std::string path = NoBackupFilePath(env, key);
      if (dir.empty() || path.empty() || !EnsureDirectory(dir)) {
        return false;
      }
      if (!WriteFileAtomically(path, SerializeAndroidNoBackupFile(key, raw_record))) {
        return false;
      }
      RemoveFromPrefs(env, key);
      return true;
    }

    if (!WriteToPrefs(env, key, Base64Encode(raw_record))) {
      return false;
    }
    const std::string nb_path = NoBackupFilePath(env, key);
    if (!nb_path.empty()) {
      unlink(nb_path.c_str());
    }
    return true;
  }

  SecureReadResult Read(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }
    if (!SecureStorage::IsSupported()) {
      return {SecureStorageStatus::Unsupported, {}};
    }
    android::Environment env_scope;
    if (!env_scope) {
      return {SecureStorageStatus::Unsupported, {}};
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame || GetApiLevel(env) < 23) {
      return {SecureStorageStatus::Unsupported, {}};
    }

    const bool prefer_no_backup = IsDeviceOnly(GetAccessibility());
    std::string raw_record;
    bool found = false;

    auto try_no_backup = [&]() -> SecureStorageStatus {
      bool missing = true;
      bool corrupt = false;
      if (ReadFromNoBackup(env, key, raw_record, missing, corrupt)) {
        found = true;
        return SecureStorageStatus::Ok;
      }
      if (corrupt) {
        return SecureStorageStatus::AccessDenied;
      }
      return SecureStorageStatus::NotFound;
    };

    auto try_prefs = [&]() -> SecureStorageStatus {
      if (ReadFromPrefs(env, key, raw_record)) {
        found = true;
        return SecureStorageStatus::Ok;
      }
      return SecureStorageStatus::NotFound;
    };

    if (prefer_no_backup) {
      const auto st = try_no_backup();
      if (st == SecureStorageStatus::AccessDenied) {
        return {SecureStorageStatus::AccessDenied, {}};
      }
      if (!found) {
        try_prefs();
      }
    } else {
      try_prefs();
      if (!found) {
        const auto st = try_no_backup();
        if (st == SecureStorageStatus::AccessDenied) {
          return {SecureStorageStatus::AccessDenied, {}};
        }
      }
    }

    if (!found) {
      return {SecureStorageStatus::NotFound, {}};
    }

    AndroidCipherRecord rec;
    if (!ParseAndroidCipherRecord(raw_record, rec)) {
      return {SecureStorageStatus::AccessDenied, {}};
    }
    return DecryptWithKeystore(env, AliasForVariant(rec.key_variant), BuildAad(scope_, key), rec);
  }

  bool Remove(const std::string& key) {
    if (!IsValidScope(scope_) || !IsValidKey(key) || !SecureStorage::IsSupported()) {
      return false;
    }
    android::Environment env_scope;
    if (!env_scope) {
      return false;
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame) {
      return false;
    }
    bool removed = RemoveFromPrefs(env, key);
    const std::string nb_path = NoBackupFilePath(env, key);
    if (!nb_path.empty() && unlink(nb_path.c_str()) == 0) {
      removed = true;
    }
    return removed;
  }

  bool Clear() {
    if (!IsValidScope(scope_) || !SecureStorage::IsSupported()) {
      return false;
    }
    android::Environment env_scope;
    if (!env_scope) {
      return false;
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame) {
      return false;
    }
    bool ok = true;

    if (jobject prefs = GetSharedPreferences(env, prefs_name_)) {
      jclass prefs_cls = env->GetObjectClass(prefs);
      if (!android::ClearException(env) && prefs_cls) {
        jmethodID edit_mid =
            env->GetMethodID(prefs_cls, "edit", "()Landroid/content/SharedPreferences$Editor;");
        if (!android::ClearException(env) && edit_mid) {
          jobject editor = env->CallObjectMethod(prefs, edit_mid);
          if (!android::ClearException(env) && editor) {
            jclass ed_cls = env->GetObjectClass(editor);
            if (!android::ClearException(env) && ed_cls) {
              jmethodID clear_mid =
                  env->GetMethodID(ed_cls, "clear", "()Landroid/content/SharedPreferences$Editor;");
              if (!android::ClearException(env) && clear_mid) {
                jmethodID commit_mid = env->GetMethodID(ed_cls, "commit", "()Z");
                if (!android::ClearException(env) && commit_mid) {
                  env->CallObjectMethod(editor, clear_mid);
                  if (android::ClearException(env)) {
                    ok = false;
                  } else {
                    const jboolean committed = env->CallBooleanMethod(editor, commit_mid);
                    if (android::ClearException(env) || committed != JNI_TRUE) {
                      ok = false;
                    }
                  }
                }
              }
            }
          }
        }
      }
    }

    const std::string dir = NoBackupScopeDir(env);
    if (!dir.empty()) {
      if (DIR* d = opendir(dir.c_str())) {
        while (struct dirent* entry = readdir(d)) {
          if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) {
            continue;
          }
          const std::string child = dir + "/" + entry->d_name;
          if (unlink(child.c_str()) != 0 && errno != ENOENT) {
            ok = false;
          }
        }
        closedir(d);
        rmdir(dir.c_str());
      }
    }
    return ok;
  }

  bool Contains(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key) || !SecureStorage::IsSupported()) {
      return false;
    }
    android::Environment env_scope;
    if (!env_scope) {
      return false;
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame) {
      return false;
    }
    if (jobject prefs = GetSharedPreferences(env, prefs_name_)) {
      jclass prefs_cls = env->GetObjectClass(prefs);
      if (!android::ClearException(env) && prefs_cls) {
        jmethodID contains_mid = env->GetMethodID(prefs_cls, "contains", "(Ljava/lang/String;)Z");
        if (!android::ClearException(env) && contains_mid) {
          jstring jkey = android::ToJavaString(env, EncodePrefsKey(key));
          if (!android::ClearException(env) && jkey) {
            const jboolean has = env->CallBooleanMethod(prefs, contains_mid, jkey);
            if (!android::ClearException(env) && has == JNI_TRUE) {
              return true;
            }
          }
        }
      }
    }
    const std::string nb_path = NoBackupFilePath(env, key);
    if (!nb_path.empty()) {
      struct stat st{};
      if (stat(nb_path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
        return true;
      }
    }
    return false;
  }

  std::vector<std::string> GetKeys() const {
    std::set<std::string> unique_keys;
    if (!IsValidScope(scope_) || !SecureStorage::IsSupported()) {
      return {};
    }
    android::Environment env_scope;
    if (!env_scope) {
      return {};
    }
    JNIEnv* env = env_scope.get();
    ScopedLocalFrame frame(env, 64);
    if (!frame) {
      return {};
    }

    // 1. Collect keys from SharedPreferences.
    if (jobject prefs = GetSharedPreferences(env, prefs_name_)) {
      jclass prefs_cls = env->GetObjectClass(prefs);
      if (!android::ClearException(env) && prefs_cls) {
        jmethodID get_all = env->GetMethodID(prefs_cls, "getAll", "()Ljava/util/Map;");
        if (!android::ClearException(env) && get_all) {
          jobject map_obj = env->CallObjectMethod(prefs, get_all);
          if (!android::ClearException(env) && map_obj) {
            jclass map_cls = env->GetObjectClass(map_obj);
            if (!android::ClearException(env) && map_cls) {
              jmethodID key_set_mid = env->GetMethodID(map_cls, "keySet", "()Ljava/util/Set;");
              if (!android::ClearException(env) && key_set_mid) {
                jobject set_obj = env->CallObjectMethod(map_obj, key_set_mid);
                if (!android::ClearException(env) && set_obj) {
                  jclass set_cls = env->GetObjectClass(set_obj);
                  if (!android::ClearException(env) && set_cls) {
                    jmethodID iter_mid =
                        env->GetMethodID(set_cls, "iterator", "()Ljava/util/Iterator;");
                    if (!android::ClearException(env) && iter_mid) {
                      jobject iter = env->CallObjectMethod(set_obj, iter_mid);
                      if (!android::ClearException(env) && iter) {
                        jclass iter_cls = env->GetObjectClass(iter);
                        if (!android::ClearException(env) && iter_cls) {
                          jmethodID has_next = env->GetMethodID(iter_cls, "hasNext", "()Z");
                          if (!android::ClearException(env) && has_next) {
                            jmethodID next_mid =
                                env->GetMethodID(iter_cls, "next", "()Ljava/lang/Object;");
                            if (!android::ClearException(env) && next_mid) {
                              while (true) {
                                const jboolean more = env->CallBooleanMethod(iter, has_next);
                                if (android::ClearException(env) || more != JNI_TRUE) {
                                  break;
                                }
                                ScopedLocalFrame iter_frame(env, 16);
                                if (!iter_frame) {
                                  break;
                                }
                                auto jkey =
                                    static_cast<jstring>(env->CallObjectMethod(iter, next_mid));
                                if (!android::ClearException(env) && jkey) {
                                  std::string decoded;
                                  if (DecodePrefsKey(android::FromJavaString(env, jkey), decoded)) {
                                    unique_keys.insert(std::move(decoded));
                                  }
                                }
                              }
                            }
                          }
                        }
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }

    // 2. Collect keys from noBackupFilesDir.
    const std::string dir = NoBackupScopeDir(env);
    if (!dir.empty()) {
      if (DIR* d = opendir(dir.c_str())) {
        while (struct dirent* entry = readdir(d)) {
          const std::string name(entry->d_name);
          if (name.size() < 4 || name.compare(name.size() - 4, 4, ".bin") != 0) {
            continue;
          }
          std::string raw_file;
          bool missing = false;
          if (ReadFileAll(dir + "/" + name, raw_file, missing)) {
            std::string stored_key;
            std::string ignored_rec;
            if (ParseAndroidNoBackupFile(raw_file, stored_key, ignored_rec)) {
              unique_keys.insert(std::move(stored_key));
            }
          }
        }
        closedir(d);
      }
    }

    return std::vector<std::string>(unique_keys.begin(), unique_keys.end());
  }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> values;
    for (const auto& key : GetKeys()) {
      SecureReadResult res = Read(key);
      if (res.status == SecureStorageStatus::Ok) {
        values.emplace(key, std::move(res.value));
      }
    }
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  std::string scope_hash_;
  std::string prefs_name_;
  std::string alias_afu_;
  std::string alias_wu_;
  mutable std::mutex mutex_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    return false;
  }
  android::Environment env_scope;
  if (!env_scope) {
    return false;
  }
  return GetApiLevel(env_scope.get()) >= 23;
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
