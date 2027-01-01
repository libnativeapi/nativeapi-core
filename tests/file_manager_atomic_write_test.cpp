#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <aclapi.h>
#else
#include <sys/stat.h>
#endif

#include "../src/file_manager.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

size_t CountDirectoryEntries(const std::filesystem::path& dir) {
  size_t count = 0;
  std::error_code ec;
  for (auto it = std::filesystem::directory_iterator(dir, ec);
       !ec && it != std::filesystem::directory_iterator(); ++it) {
    ++count;
  }
  return count;
}

}  // namespace

int main() {
  using nativeapi::FileManager;
  using nativeapi::FileReadTextStatus;

  const auto& fm = FileManager::GetInstance();
  const auto unique_suffix = std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const auto tmp_dir =
      std::filesystem::temp_directory_path() / ("nativeapi_atomic_write_test_" + unique_suffix);
  std::error_code setup_ec;
  const bool created_tmp_dir = std::filesystem::create_directory(tmp_dir, setup_ec);
  if (setup_ec || !created_tmp_dir) {
    std::cerr << "FAIL: create temporary test directory ("
              << (setup_ec ? setup_ec.message() : "already exists") << ")"
              << std::endl;
    return 1;
  }

  struct Cleanup {
    std::filesystem::path dir;
    bool owned = false;
    ~Cleanup() {
      if (!owned) {
        return;
      }
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  } cleanup{tmp_dir, true};

  // 1. Invalid paths are rejected without leaving temp files behind.
  {
    Check(!fm.WritePrivateUtf8TextFileAtomically("", "hello"),
          "empty path returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(std::string("a\0b", 3), "hello"),
          "embedded NUL path returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              tmp_dir.u8string() + "/" + std::string("\xFF\xFE.txt", 6), "hello"),
          "invalid UTF-8 path returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(tmp_dir.u8string(), "hello"),
          "existing directory path returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(tmp_dir.u8string() + "/", "hello"),
          "trailing slash path returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              (tmp_dir / "missing_parent" / "secret.txt").u8string(), "hello"),
          "missing parent directory returns false");
    Check(CountDirectoryEntries(tmp_dir) == 0,
          "invalid path attempts leave no stray temp files");
  }

  // 2. Invalid UTF-8 or embedded NUL text is rejected before creating files.
  {
    const auto rejected_path = tmp_dir / "rejected.txt";
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              rejected_path.u8string(), std::string("abc\0def", 7)),
          "embedded NUL text returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              rejected_path.u8string(), std::string("\xFF\xFE\x80", 3)),
          "invalid raw UTF-8 text returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              rejected_path.u8string(), std::string("\xED\xA0\x80", 3)),
          "UTF-16 surrogate text returns false");
    Check(!fm.WritePrivateUtf8TextFileAtomically(
              rejected_path.u8string(), std::string("\xC0\xAF", 2)),
          "overlong UTF-8 text returns false");
    Check(!std::filesystem::exists(rejected_path),
          "rejected writes do not create target file");
    Check(CountDirectoryEntries(tmp_dir) == 0,
          "rejected writes leave no stray temp files");
  }

  // 3. Fresh write of valid UTF-8 text succeeds with private permissions.
  const auto target_path = tmp_dir / "config.toml";
  const std::string initial_text =
      "name = \"深海主题 — Café 🔐\"\nmode = \"private\"\n";
  {
    Check(fm.WritePrivateUtf8TextFileAtomically(target_path.u8string(), initial_text),
          "fresh atomic write succeeds");
    const auto read_back = fm.ReadUtf8TextFile(target_path.u8string());
    Check(read_back.status == FileReadTextStatus::Ok && read_back.content == initial_text,
          "written UTF-8 content round-trips verbatim");
    Check(CountDirectoryEntries(tmp_dir) == 1,
          "fresh write leaves no stray temp files");

#if !defined(_WIN32)
    struct stat st {};
    Check(::stat(target_path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600,
          "POSIX file permissions are strictly 0600");
#else
    PSECURITY_DESCRIPTOR sd = nullptr;
    PACL dacl = nullptr;
    std::wstring wide_target = target_path.wstring();
    const DWORD sec_err = GetNamedSecurityInfoW(
        wide_target.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &dacl, nullptr, &sd);
    Check(sec_err == ERROR_SUCCESS && dacl != nullptr && sd != nullptr,
          "Windows file has readable DACL");
    if (sd != nullptr) {
      SECURITY_DESCRIPTOR_CONTROL control = 0;
      DWORD revision = 0;
      Check(GetSecurityDescriptorControl(sd, &control, &revision) &&
                (control & SE_DACL_PROTECTED) != 0,
            "Windows DACL is protected against inheritance");
      ACL_SIZE_INFORMATION acl_info{};
      Check(dacl != nullptr &&
                GetAclInformation(dacl, &acl_info, sizeof(acl_info), AclSizeInformation) &&
                acl_info.AceCount == 1,
            "Windows DACL contains a single owner ACE");
      LocalFree(sd);
    }
#endif
  }

  // 4. Atomic overwrite replaces content cleanly; failed overwrite preserves previous content.
  {
    const std::string updated_text = "updated = true\n";
    Check(fm.WritePrivateUtf8TextFileAtomically(target_path.u8string(), updated_text),
          "atomic overwrite succeeds");
    const auto read_updated = fm.ReadUtf8TextFile(target_path.u8string());
    Check(read_updated.status == FileReadTextStatus::Ok &&
              read_updated.content == updated_text,
          "overwritten content matches new text");
    Check(CountDirectoryEntries(tmp_dir) == 1,
          "atomic overwrite leaves no stray temp files");

    Check(!fm.WritePrivateUtf8TextFileAtomically(
              target_path.u8string(), std::string("bad\0text", 8)),
          "failed overwrite with NUL returns false");
    const auto read_preserved = fm.ReadUtf8TextFile(target_path.u8string());
    Check(read_preserved.status == FileReadTextStatus::Ok &&
              read_preserved.content == updated_text,
          "failed overwrite preserves existing file content");
    Check(CountDirectoryEntries(tmp_dir) == 1,
          "failed overwrite leaves no stray temp files");
  }

  // 5. Empty text write and non-ASCII path write succeed.
  {
    const auto empty_path = tmp_dir / "empty.txt";
    Check(fm.WritePrivateUtf8TextFileAtomically(empty_path.u8string(), ""),
          "empty UTF-8 text write succeeds");
    const auto read_empty = fm.ReadUtf8TextFile(empty_path.u8string());
    Check(read_empty.status == FileReadTextStatus::Ok && read_empty.content.empty(),
          "empty file reads back as Ok with empty content");
    Check(CountDirectoryEntries(tmp_dir) == 2,
          "empty write leaves no stray temp files");

    const auto unicode_path = tmp_dir / std::filesystem::u8path("配置_café.toml");
    const std::string unicode_text = "locale = \"zh-CN\"\n";
    Check(fm.WritePrivateUtf8TextFileAtomically(unicode_path.u8string(), unicode_text),
          "non-ASCII path atomic write succeeds");
    const auto read_unicode = fm.ReadUtf8TextFile(unicode_path.u8string());
    Check(read_unicode.status == FileReadTextStatus::Ok &&
              read_unicode.content == unicode_text,
          "non-ASCII path content round-trips verbatim");
    Check(CountDirectoryEntries(tmp_dir) == 3,
          "non-ASCII path write leaves no stray temp files");
  }

  if (g_failures == 0) {
    std::cout << "file_manager_atomic_write_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
