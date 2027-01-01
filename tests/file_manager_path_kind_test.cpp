#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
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

void WriteBytes(const std::filesystem::path& path, const std::string& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
  const auto u8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

#if !defined(_WIN32)
struct ScopedChmod {
  std::filesystem::path path;
  mode_t restore_mode;
  bool active = false;

  ScopedChmod(std::filesystem::path p, mode_t temp_mode, mode_t restore)
      : path(std::move(p)), restore_mode(restore) {
    active = (::chmod(path.c_str(), temp_mode) == 0);
  }

  ~ScopedChmod() {
    if (active) {
      ::chmod(path.c_str(), restore_mode);
    }
  }
};
#endif

}  // namespace

int main() {
  using nativeapi::FileManager;
  using nativeapi::FilePathKind;

  Check(static_cast<int>(FilePathKind::Unknown) == 0,
        "FilePathKind::Unknown has value 0");

  const auto& fm = FileManager::GetInstance();
  const auto unique_suffix = std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const auto tmp_dir =
      std::filesystem::temp_directory_path() / ("nativeapi_path_kind_test_" + unique_suffix);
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

  // 1. Invalid inputs.
  {
    Check(fm.GetPathKind("") == FilePathKind::Unknown,
          "empty path returns Unknown");
    Check(fm.GetPathKind(std::string("a\0b", 3)) == FilePathKind::Unknown,
          "interior NUL path returns Unknown");
    Check(fm.GetPathKind(std::string("\xFF\xFE", 2)) == FilePathKind::Unknown,
          "invalid UTF-8 bytes return Unknown");
    Check(fm.GetPathKind(std::string("\xED\xA0\x80", 3)) == FilePathKind::Unknown,
          "UTF-16 surrogate sequence returns Unknown");
    Check(fm.GetPathKind(std::string("\xC0\xAF", 2)) == FilePathKind::Unknown,
          "overlong UTF-8 sequence returns Unknown");
  }

  // 2. Regular file, directory, and missing path.
  const auto regular_file = tmp_dir / "regular.txt";
  const auto sub_dir = tmp_dir / "subdir";
  WriteBytes(regular_file, "hello");
  std::filesystem::create_directory(sub_dir, setup_ec);
  {
    Check(fm.GetPathKind(PathToUtf8(regular_file)) == FilePathKind::File,
          "regular file returns File");
    Check(fm.GetPathKind(PathToUtf8(sub_dir)) == FilePathKind::Directory,
          "directory returns Directory");
    Check(fm.GetPathKind(PathToUtf8(tmp_dir / "does_not_exist")) == FilePathKind::Unknown,
          "missing path returns Unknown");
  }

  // 3. Extensions are not decisive.
  {
    const auto dir_with_ext = tmp_dir / "folder.txt";
    std::filesystem::create_directory(dir_with_ext, setup_ec);
    Check(fm.GetPathKind(PathToUtf8(dir_with_ext)) == FilePathKind::Directory,
          "directory with .txt extension returns Directory");

    const auto file_without_ext = tmp_dir / "README";
    WriteBytes(file_without_ext, "plain");
    Check(fm.GetPathKind(PathToUtf8(file_without_ext)) == FilePathKind::File,
          "file without extension returns File");
  }

  // 4. Unicode paths (CJK, accented Latin).
  {
    const auto unicode_dir =
        tmp_dir / std::filesystem::u8path("\xE7\x9B\xAE\xE5\xBD\x95_Caf\xC3\xA9");
    std::filesystem::create_directory(unicode_dir, setup_ec);
    Check(!setup_ec && fm.GetPathKind(PathToUtf8(unicode_dir)) == FilePathKind::Directory,
          "Unicode directory returns Directory");

    const auto unicode_file =
        unicode_dir / std::filesystem::u8path("\xE6\x96\x87\xE4\xBB\xB6_na\xC3\xAF" "ve.md");
    WriteBytes(unicode_file, "utf8");
    Check(fm.GetPathKind(PathToUtf8(unicode_file)) == FilePathKind::File,
          "Unicode regular file returns File");
  }

  // 5. Symlinks (follow symlinks; broken symlinks return Unknown).
  {
    std::error_code sym_ec;
    const auto file_link = tmp_dir / "link_to_file";
    std::filesystem::create_symlink(regular_file, file_link, sym_ec);
    if (!sym_ec) {
      Check(fm.GetPathKind(PathToUtf8(file_link)) == FilePathKind::File,
            "symlink to regular file returns File");
    }

    sym_ec.clear();
    const auto dir_link = tmp_dir / "link_to_dir";
    std::filesystem::create_directory_symlink(sub_dir, dir_link, sym_ec);
    if (!sym_ec) {
      Check(fm.GetPathKind(PathToUtf8(dir_link)) == FilePathKind::Directory,
            "symlink to directory returns Directory");
    }

    sym_ec.clear();
    const auto broken_link = tmp_dir / "broken_link";
    std::filesystem::create_symlink(tmp_dir / "missing_target", broken_link, sym_ec);
    if (!sym_ec) {
      Check(fm.GetPathKind(PathToUtf8(broken_link)) == FilePathKind::Unknown,
            "broken symlink returns Unknown");
    }
  }

  // 6. Special files and metadata-only / inaccessible behavior.
#if defined(_WIN32)
  {
    Check(fm.GetPathKind("NUL") == FilePathKind::Unknown,
          "Windows NUL device returns Unknown");
  }
#else
  {
    Check(fm.GetPathKind("/dev/null") == FilePathKind::Unknown,
          "POSIX /dev/null char device returns Unknown");

    const auto fifo_path = tmp_dir / "test.fifo";
    if (::mkfifo(fifo_path.c_str(), 0600) == 0) {
      Check(fm.GetPathKind(PathToUtf8(fifo_path)) == FilePathKind::Unknown,
            "POSIX FIFO special file returns Unknown");
    }

    if (::geteuid() != 0) {
      // Unreadable file still resolves via stat() without reading contents.
      const auto unreadable_file = tmp_dir / "unreadable.dat";
      WriteBytes(unreadable_file, "secret");
      {
        ScopedChmod guard(unreadable_file, 0000, 0600);
        if (guard.active) {
          Check(fm.GetPathKind(PathToUtf8(unreadable_file)) == FilePathKind::File,
                "unreadable regular file still returns File without reading contents");
        }
      }

      // Entry inside an unsearchable directory is inaccessible -> Unknown.
      const auto locked_dir = tmp_dir / "locked_dir";
      std::error_code locked_ec;
      if (std::filesystem::create_directory(locked_dir, locked_ec) && !locked_ec) {
        const auto hidden_file = locked_dir / "inside.txt";
        WriteBytes(hidden_file, "hidden");
        ScopedChmod guard(locked_dir, 0000, 0700);
        if (guard.active) {
          Check(fm.GetPathKind(PathToUtf8(hidden_file)) == FilePathKind::Unknown,
                "path inside inaccessible directory returns Unknown");
        }
      }
    }
  }
#endif

  // 7. MoveToTrash and OpenPathWithApplication input rejection (inert strings only).
  {
    Check(!fm.MoveToTrash(""), "MoveToTrash rejects empty path");
    Check(!fm.MoveToTrash("relative/file.txt"), "MoveToTrash rejects relative path");
    Check(!fm.MoveToTrash(std::string("/tmp/a\0b", 8)),
          "MoveToTrash rejects embedded NUL");
    Check(!fm.MoveToTrash(std::string("/tmp/\xFF\xFE", 7)),
          "MoveToTrash rejects invalid UTF-8");
    Check(!fm.MoveToTrash(std::string("/tmp/\xED\xA0\x80", 8)),
          "MoveToTrash rejects UTF-16 surrogate UTF-8");
#if defined(_WIN32)
    Check(!fm.MoveToTrash("C:\\"), "MoveToTrash rejects Windows drive root");
    Check(!fm.MoveToTrash("C:/"), "MoveToTrash rejects Windows drive root with slash");
    Check(!fm.MoveToTrash("C:relative.txt"), "MoveToTrash rejects drive-relative path");
    Check(!fm.MoveToTrash("\\root_relative.txt"), "MoveToTrash rejects root-relative path");
    Check(!fm.MoveToTrash("\\\\server\\share\\file.txt"),
          "MoveToTrash rejects Windows UNC path");
    Check(!fm.MoveToTrash("//server/share/file.txt"),
          "MoveToTrash rejects forward-slash UNC path");
    Check(!fm.MoveToTrash("\\\\?\\C:\\file.txt"),
          "MoveToTrash rejects Windows extended-length device namespace");
    Check(!fm.MoveToTrash("\\\\.\\C:\\file.txt"),
          "MoveToTrash rejects Windows device namespace");
    Check(!fm.MoveToTrash("\\??\\C:\\file.txt"),
          "MoveToTrash rejects Windows NT namespace");
    Check(!fm.MoveToTrash("C:\\temp\\."), "MoveToTrash rejects trailing dot");
    Check(!fm.MoveToTrash("C:\\temp\\.."), "MoveToTrash rejects trailing double-dot");
    Check(!fm.MoveToTrash("C:\\temp\\..\\"), "MoveToTrash rejects trailing double-dot with slash");
    Check(!fm.MoveToTrash("C:\\temp\\file.txt:stream"),
          "MoveToTrash rejects Windows alternate data stream");
    Check(!fm.MoveToTrash("C:\\temp\\file.txt."),
          "MoveToTrash rejects Windows trailing-dot alias");
    Check(!fm.MoveToTrash("C:\\temp\\file.txt "),
          "MoveToTrash rejects Windows trailing-space alias");
    Check(!fm.MoveToTrash("C:\\temp\\..."),
          "MoveToTrash rejects Windows dot-only alias");
#else
    Check(!fm.MoveToTrash("/"), "MoveToTrash rejects POSIX root");
    Check(!fm.MoveToTrash("///"), "MoveToTrash rejects repeated POSIX root slashes");
    Check(!fm.MoveToTrash("/."), "MoveToTrash rejects root trailing dot");
    Check(!fm.MoveToTrash("/.."), "MoveToTrash rejects root trailing double-dot");
    Check(!fm.MoveToTrash("/tmp/."), "MoveToTrash rejects trailing dot");
    Check(!fm.MoveToTrash("/tmp/.."), "MoveToTrash rejects trailing double-dot");
    Check(!fm.MoveToTrash("/tmp/./"), "MoveToTrash rejects trailing dot with slash");
    Check(!fm.MoveToTrash("/tmp/../"), "MoveToTrash rejects trailing double-dot with slash");
#endif

    Check(!fm.OpenPathWithApplication("", "/nonexistent/app"),
          "OpenPathWithApplication rejects empty path");
    Check(!fm.OpenPathWithApplication("/nonexistent/file", ""),
          "OpenPathWithApplication rejects empty application_path");
    Check(!fm.OpenPathWithApplication("relative/file", "/nonexistent/app"),
          "OpenPathWithApplication rejects relative path");
    Check(!fm.OpenPathWithApplication("/nonexistent/file", "relative/app"),
          "OpenPathWithApplication rejects relative application_path");
    Check(!fm.OpenPathWithApplication(std::string("/tmp/a\0b", 8), "/nonexistent/app"),
          "OpenPathWithApplication rejects embedded NUL in path");
    Check(!fm.OpenPathWithApplication("/nonexistent/file", std::string("/tmp/a\0b", 8)),
          "OpenPathWithApplication rejects embedded NUL in application_path");
    Check(!fm.OpenPathWithApplication(std::string("/tmp/\xFF", 6), "/nonexistent/app"),
          "OpenPathWithApplication rejects invalid UTF-8 in path");
    Check(!fm.OpenPathWithApplication("/nonexistent/file", std::string("/tmp/\xFF", 6)),
          "OpenPathWithApplication rejects invalid UTF-8 in application_path");
#if defined(_WIN32)
    Check(!fm.OpenPathWithApplication("\\\\server\\share\\file.txt", "C:\\app.exe"),
          "OpenPathWithApplication rejects UNC target path");
    Check(!fm.OpenPathWithApplication("C:\\file.txt", "\\\\server\\share\\app.exe"),
          "OpenPathWithApplication rejects UNC application_path");
    Check(!fm.OpenPathWithApplication("\\\\?\\C:\\file.txt", "C:\\app.exe"),
          "OpenPathWithApplication rejects device namespace target path");
    Check(!fm.OpenPathWithApplication("C:\\file.txt", "C:\\"),
          "OpenPathWithApplication rejects drive root application_path");
    Check(!fm.OpenPathWithApplication("C:\\file.txt", "C:\\app\\.."),
          "OpenPathWithApplication rejects trailing double-dot application_path");
#else
    Check(!fm.OpenPathWithApplication("/nonexistent/file", "/"),
          "OpenPathWithApplication rejects root application_path");
    Check(!fm.OpenPathWithApplication("/nonexistent/file", "/usr/bin/.."),
          "OpenPathWithApplication rejects trailing double-dot application_path");
#endif
  }

  if (g_failures == 0) {
    std::cout << "file_manager_path_kind_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
