#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../src/capi/file_manager_c.h"
#include "../src/file_manager.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

void WriteBytes(const std::filesystem::path& path, const std::string& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

int main() {
  using nativeapi::FileManager;
  using nativeapi::FileReadTextResult;
  using nativeapi::FileReadTextStatus;

  const auto& fm = FileManager::GetInstance();
  const auto unique_suffix = std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const auto tmp_dir =
      std::filesystem::temp_directory_path() / ("nativeapi_read_utf8_test_" + unique_suffix);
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

  // 1. Invalid path (empty or embedded NUL).
  {
    const auto r1 = fm.ReadUtf8TextFile("");
    Check(r1.status == FileReadTextStatus::InvalidPath && r1.content.empty(),
          "empty path returns InvalidPath");
    const auto r2 = fm.ReadUtf8TextFile(std::string("a\0b", 3));
    Check(r2.status == FileReadTextStatus::InvalidPath && r2.content.empty(),
          "embedded NUL path returns InvalidPath");
  }

  // 2. Empty file succeeds with Ok and empty content (distinct from NotFound).
  {
    const auto empty_path = tmp_dir / "empty.toml";
    WriteBytes(empty_path, "");
    const auto r = fm.ReadUtf8TextFile(empty_path.string());
    Check(r.status == FileReadTextStatus::Ok && r.content.empty(),
          "empty file returns Ok with empty content");
  }

  // 3. Valid UTF-8 with Unicode (CJK, accented Latin, emoji, TOML-like content).
  {
    const auto unicode_path = tmp_dir / "theme.toml";
    const std::string expected =
        "name = \"深海主题 — Café 🎨\"\naccent = \"#3b82f6\"\nfont = \"PingFang SC\"\n";
    WriteBytes(unicode_path, expected);
    const auto r = fm.ReadUtf8TextFile(unicode_path.string());
    Check(r.status == FileReadTextStatus::Ok && r.content == expected,
          "Unicode UTF-8 content round-trips verbatim");

    // Verify C ABI round-trip.
    native_file_read_text_result_t c_res =
        native_file_manager_read_utf8_text_file(unicode_path.string().c_str(), 0);
    Check(c_res.status == NATIVE_FILE_READ_TEXT_STATUS_OK && c_res.content != nullptr &&
              std::string(c_res.content) == expected,
          "C ABI read_utf8_text_file returns Ok with matching Unicode text");
    native_file_read_text_result_free(&c_res);
  }

  // 4. Missing file returns NotFound.
  {
    const auto r = fm.ReadUtf8TextFile((tmp_dir / "missing.toml").string());
    Check(r.status == FileReadTextStatus::NotFound && r.content.empty(),
          "missing file returns NotFound");
  }

  // 5. Directory returns NotAFile.
  {
    const auto r = fm.ReadUtf8TextFile(tmp_dir.string());
    Check(r.status == FileReadTextStatus::NotAFile && r.content.empty(),
          "directory path returns NotAFile");
  }

  // 6. Size limit returns TooLarge.
  {
    const auto big_path = tmp_dir / "big.txt";
    WriteBytes(big_path, std::string(128, 'a'));
    const auto r_too_big = fm.ReadUtf8TextFile(big_path.string(), 64);
    Check(r_too_big.status == FileReadTextStatus::TooLarge && r_too_big.content.empty(),
          "file exceeding max_bytes returns TooLarge");
    const auto r_exact = fm.ReadUtf8TextFile(big_path.string(), 128);
    Check(r_exact.status == FileReadTextStatus::Ok && r_exact.content.size() == 128,
          "file at exact max_bytes succeeds");
  }

  // 7. Invalid UTF-8 sequences return InvalidUtf8.
  {
    const auto bad_bytes_path = tmp_dir / "bad.bin";
    WriteBytes(bad_bytes_path, std::string("\xFF\xFE\x80", 3));
    const auto r1 = fm.ReadUtf8TextFile(bad_bytes_path.string());
    Check(r1.status == FileReadTextStatus::InvalidUtf8 && r1.content.empty(),
          "invalid raw bytes return InvalidUtf8");

    const auto surrogate_path = tmp_dir / "surrogate.bin";
    WriteBytes(surrogate_path, std::string("\xED\xA0\x80", 3));
    const auto r2 = fm.ReadUtf8TextFile(surrogate_path.string());
    Check(r2.status == FileReadTextStatus::InvalidUtf8 && r2.content.empty(),
          "UTF-16 surrogate sequence returns InvalidUtf8");

    const auto overlong_path = tmp_dir / "overlong.bin";
    WriteBytes(overlong_path, std::string("\xC0\xAF", 2));
    const auto r3 = fm.ReadUtf8TextFile(overlong_path.string());
    Check(r3.status == FileReadTextStatus::InvalidUtf8 && r3.content.empty(),
          "overlong UTF-8 sequence returns InvalidUtf8");
  }

#if !defined(_WIN32)
  // 8. Unreadable file returns PermissionDenied (skip when running as root).
  if (::geteuid() != 0) {
    const auto denied_path = tmp_dir / "denied.txt";
    WriteBytes(denied_path, "secret");
    ::chmod(denied_path.c_str(), 0000);
    const auto r = fm.ReadUtf8TextFile(denied_path.string());
    ::chmod(denied_path.c_str(), 0600);
    Check(r.status == FileReadTextStatus::PermissionDenied && r.content.empty(),
          "unreadable file returns PermissionDenied");
  }
#endif

  if (g_failures == 0) {
    std::cout << "file_manager_read_utf8_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
