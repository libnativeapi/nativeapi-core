#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "../src/capi/common_c.h"
#include "../src/capi/file_dialog_c.h"
#include "../src/capi/file_manager_c.h"
#include "../src/capi/message_dialog_c.h"
#include "../src/file_dialog.h"
#include "../src/file_manager.h"
#include "../src/foundation/dispatcher.h"
#include "../src/message_dialog.h"
#include "../src/platform/shared/file_io_common.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

bool WaitForFlag(const std::atomic<bool>& flag, int max_ms = 5000) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(max_ms);
  while (!flag.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline) {
    if (!nativeapi::RunMainThreadLoopFor(20)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  return flag.load(std::memory_order_acquire);
}

uint64_t Fnv1a64File(const std::filesystem::path& path, int64_t& out_size) {
  std::ifstream in(path, std::ios::binary);
  out_size = -1;
  if (!in.is_open()) {
    return 0;
  }
  uint64_t hash = 14695981039346656037ULL;
  char buf[65536];
  int64_t total = 0;
  while (in) {
    in.read(buf, sizeof(buf));
    const std::streamsize n = in.gcount();
    if (n <= 0) break;
    for (std::streamsize i = 0; i < n; ++i) {
      hash ^= static_cast<unsigned char>(buf[i]);
      hash *= 1099511628211ULL;
    }
    total += static_cast<int64_t>(n);
  }
  out_size = total;
  return hash;
}

}  // namespace

int main() {
  using namespace nativeapi;
  SetMainThread();

  // 1. Unit tests for shared file_io helpers.
  {
    Check(file_io::PercentDecode("hello%20world%2Ftest") == "hello world/test",
          "PercentDecode decodes %20 and %2F");
    Check(file_io::UriToLocalPathIfFileScheme("file:///tmp/my%20file.txt") == "/tmp/my file.txt",
          "UriToLocalPathIfFileScheme strips file:// and decodes percent-escapes");
    Check(file_io::UriToLocalPathIfFileScheme("/tmp/plain.txt") == "/tmp/plain.txt",
          "UriToLocalPathIfFileScheme preserves plain paths");
    Check(file_io::ExtractDisplayName("content://com.example/doc/sample%20report.pdf?foo=1") ==
              "sample report.pdf",
          "ExtractDisplayName strips query and decodes content URI filename");
    Check(file_io::InferMimeTypeFromName("photo.PNG") == "image/png",
          "InferMimeTypeFromName handles uppercase extensions");
    Check(file_io::InferMimeTypeFromName("archive.bin") == "application/octet-stream",
          "InferMimeTypeFromName falls back to application/octet-stream");
    Check(file_io::Base64DecodedSize("aGVsbG8=") == 5,
          "Base64DecodedSize returns exact byte count");
    Check(file_io::Base64DecodedSize("") == 0, "Base64DecodedSize handles empty string");
  }

  const auto& fm = FileManager::GetInstance();
  const auto tmp_root =
      std::filesystem::temp_directory_path() / "nativeapi_file_io_streaming_test_152";
  std::filesystem::remove_all(tmp_root);
  std::filesystem::create_directories(tmp_root);

  struct Cleanup {
    std::filesystem::path dir;
    std::vector<std::string> extra_files;
    ~Cleanup() {
      std::error_code ec;
      for (const auto& f : extra_files) {
        std::filesystem::remove(f, ec);
      }
      std::filesystem::remove_all(dir, ec);
    }
  } cleanup{tmp_root, {}};

  // 2. Multi-chunk streaming test (4 MiB = 64 x 64 KB chunks) via ImportUriToCacheAsync &
  //    ExportFileToUriAsync.
  const auto src_file = tmp_root / "large sample 4mb.bin";
  constexpr size_t kTestBytes = 4 * 1024 * 1024 + 137;  // non-aligned chunk boundary
  {
    std::ofstream out(src_file, std::ios::binary | std::ios::trunc);
    std::vector<char> chunk(65536);
    size_t remaining = kTestBytes;
    uint32_t seed = 0x12345678U;
    while (remaining > 0) {
      const size_t n = std::min(remaining, chunk.size());
      for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525U + 1013904223U;
        chunk[i] = static_cast<char>((seed >> 24) & 0xFF);
      }
      out.write(chunk.data(), static_cast<std::streamsize>(n));
      remaining -= n;
    }
  }

  int64_t expected_size = -1;
  const uint64_t expected_hash = Fnv1a64File(src_file, expected_size);
  Check(expected_size == static_cast<int64_t>(kTestBytes), "source 4 MiB file written");

  // 2a. ImportUriToCacheAsync with file:// percent-encoded URI.
  {
    std::string uri = "file://" + src_file.string();
    // Replace spaces with %20.
    std::string encoded_uri;
    for (char c : uri) {
      if (c == ' ') {
        encoded_uri += "%20";
      } else {
        encoded_uri.push_back(c);
      }
    }

    std::atomic<bool> done{false};
    FileImportResult imported;
    bool on_main = false;
    fm.ImportUriToCacheAsync(encoded_uri, [&](const FileImportResult& res) {
      imported = res;
      on_main = IsMainThread();
      done.store(true, std::memory_order_release);
    });
    Check(WaitForFlag(done), "ImportUriToCacheAsync completes within timeout");
    Check(on_main, "ImportUriToCacheAsync delivers callback on main thread");
    Check(imported.status == FileReadTextStatus::Ok, "ImportUriToCacheAsync returns Ok");
    Check(!imported.local_path.empty(), "ImportUriToCacheAsync returns non-empty local_path");
    Check(imported.display_name == "large sample 4mb.bin",
          "ImportUriToCacheAsync preserves decoded display_name");
    Check(imported.byte_size == static_cast<int64_t>(kTestBytes),
          "ImportUriToCacheAsync reports exact byte_size");

    if (!imported.local_path.empty()) {
      cleanup.extra_files.push_back(imported.local_path);
      int64_t actual_size = -1;
      const uint64_t actual_hash = Fnv1a64File(imported.local_path, actual_size);
      Check(actual_size == expected_size && actual_hash == expected_hash,
            "Imported 4 MiB cache file matches source byte-for-byte");

      // 2b. ExportFileToUriAsync back to a new destination via file:// URI.
      const auto exported_path = tmp_root / "exported_roundtrip.bin";
      std::atomic<bool> export_done{false};
      bool export_ok = false;
      bool export_on_main = false;
      fm.ExportFileToUriAsync(imported.local_path, "file://" + exported_path.string(),
                              [&](bool ok) {
                                export_ok = ok;
                                export_on_main = IsMainThread();
                                export_done.store(true, std::memory_order_release);
                              });
      Check(WaitForFlag(export_done), "ExportFileToUriAsync completes within timeout");
      Check(export_ok && export_on_main, "ExportFileToUriAsync succeeds on main thread");
      int64_t exported_size = -1;
      const uint64_t exported_hash = Fnv1a64File(exported_path, exported_size);
      Check(exported_size == expected_size && exported_hash == expected_hash,
            "Exported 4 MiB file matches source byte-for-byte");
    }
  }

  // 3. Invalid paths & error handling for ImportUriToCacheAsync / ExportFileToUriAsync.
  {
    std::atomic<bool> done{false};
    FileImportResult res;
    fm.ImportUriToCacheAsync("", [&](const FileImportResult& r) {
      res = r;
      done.store(true, std::memory_order_release);
    });
    Check(done.load() && res.status == FileReadTextStatus::InvalidPath,
          "ImportUriToCacheAsync rejects empty URI with InvalidPath");

    std::atomic<bool> missing_done{false};
    FileImportResult missing_res;
    fm.ImportUriToCacheAsync((tmp_root / "does_not_exist.txt").string(),
                             [&](const FileImportResult& r) {
                               missing_res = r;
                               missing_done.store(true, std::memory_order_release);
                             });
    Check(WaitForFlag(missing_done) && missing_res.status == FileReadTextStatus::NotFound,
          "ImportUriToCacheAsync reports NotFound for missing source");

    std::atomic<bool> exp_done{false};
    bool exp_ok = true;
    fm.ExportFileToUriAsync("", (tmp_root / "out.bin").string(), [&](bool ok) {
      exp_ok = ok;
      exp_done.store(true, std::memory_order_release);
    });
    Check(exp_done.load() && !exp_ok, "ExportFileToUriAsync rejects empty source_path");
  }

  // 4. C ABI round-trip for ImportUriToCacheAsync & ExportFileToUriAsync.
  {
    struct CImportCtx {
      std::atomic<bool> done{false};
      std::atomic<bool> released{false};
      native_file_read_text_status_t status = NATIVE_FILE_READ_TEXT_STATUS_IO_ERROR;
      std::string local_path;
      int64_t byte_size = -1;
    };
    const auto small_src = tmp_root / "cabi_note.txt";
    {
      std::ofstream out(small_src, std::ios::binary | std::ios::trunc);
      out << "hello nativeapi 152";
    }
    auto* ctx = new CImportCtx();
    native_file_manager_import_uri_to_cache_async(
        small_src.string().c_str(),
        +[](const native_file_import_result_t* res, native_event_delivery_t delivery, void* ud) {
          auto* c = static_cast<CImportCtx*>(ud);
          if (res) {
            c->status = res->status;
            c->local_path = res->local_path ? res->local_path : "";
            c->byte_size = res->byte_size;
          }
          native_event_delivery_complete(delivery, false);
          c->done.store(true, std::memory_order_release);
        },
        ctx,
        +[](void* ud) {
          static_cast<CImportCtx*>(ud)->released.store(true, std::memory_order_release);
        });
    Check(WaitForFlag(ctx->done), "C ABI import_uri_to_cache_async completes");
    Check(ctx->status == NATIVE_FILE_READ_TEXT_STATUS_OK && ctx->byte_size == 19 &&
              !ctx->local_path.empty(),
          "C ABI import_uri_to_cache_async returns Ok with matching byte_size");
    if (!ctx->local_path.empty()) {
      cleanup.extra_files.push_back(ctx->local_path);
    }
    delete ctx;
  }

  // 5. FileDialog new methods (GetSelectedFileSize / CopySelectedFileToPathAsync /
  //    WriteSavedFileFromPathAsync) bounds & invalid-state safety + C ABI.
  {
    FileDialog open_dialog(FileDialogMode::OpenFile);
    Check(open_dialog.GetSelectedFileSize(0) == -1,
          "FileDialog::GetSelectedFileSize(0) returns -1 with no selection");

    std::atomic<bool> copy_done{false};
    bool copy_ok = true;
    open_dialog.CopySelectedFileToPathAsync(0, (tmp_root / "no_copy.bin").string(), [&](bool ok) {
      copy_ok = ok;
      copy_done.store(true, std::memory_order_release);
    });
    Check(WaitForFlag(copy_done) && !copy_ok,
          "CopySelectedFileToPathAsync fails cleanly when index out of range");

    std::atomic<bool> write_done{false};
    bool write_ok = true;
    open_dialog.WriteSavedFileFromPathAsync(src_file.string(), [&](bool ok) {
      write_ok = ok;
      write_done.store(true, std::memory_order_release);
    });
    Check(write_done.load() && !write_ok,
          "WriteSavedFileFromPathAsync fails cleanly on non-SaveFile mode");

    native_file_dialog_t c_dlg = native_file_dialog_create(NATIVE_FILE_DIALOG_MODE_OPEN_FILE);
    Check(c_dlg != NATIVE_INVALID_FILE_DIALOG, "C ABI file_dialog_create succeeds");
    Check(native_file_dialog_get_selected_file_size(c_dlg, 0) == -1,
          "C ABI file_dialog_get_selected_file_size returns -1 with no selection");
    native_file_dialog_free(c_dlg);
  }

  // 6. MessageDialog C ABI open_async safety on invalid handle.
  {
    native_message_dialog_open_async(NATIVE_INVALID_MESSAGE_DIALOG, nullptr, nullptr, nullptr);
  }

  if (g_failures == 0) {
    std::cout << "file_io_streaming_async_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
