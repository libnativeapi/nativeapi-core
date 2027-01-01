#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
// clang-format off
#include <windows.h>
#undef GetCurrentTime
#include <shobjidl.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../share_manager_impl.h"
#include "../../window.h"
#include "string_utils_windows.h"
#include "ui_thread_windows.h"

namespace nativeapi::share_internal {
namespace {

namespace DT = winrt::Windows::ApplicationModel::DataTransfer;
namespace Storage = winrt::Windows::Storage;
namespace Streams = winrt::Windows::Storage::Streams;
namespace Foundation = winrt::Windows::Foundation;

std::string GetTempDirectoryUtf8() {
  wchar_t buf[MAX_PATH + 1] = {};
  const DWORD len = GetTempPathW(MAX_PATH, buf);
  if (len == 0 || len > MAX_PATH) {
    return {};
  }
  return WStringToString(buf, static_cast<int>(len));
}

HWND FindProcessVisibleWindow() {
  struct SearchCtx {
    DWORD pid;
    HWND found;
  } ctx{GetCurrentProcessId(), nullptr};

  EnumWindows(
      [](HWND hwnd, LPARAM lparam) -> BOOL {
        auto* c = reinterpret_cast<SearchCtx*>(lparam);
        DWORD win_pid = 0;
        GetWindowThreadProcessId(hwnd, &win_pid);
        if (win_pid == c->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) {
          c->found = hwnd;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&ctx));
  return ctx.found;
}

HWND ResolveShareHwnd(const std::shared_ptr<Window>& parent_window) {
  if (parent_window) {
    HWND explicit_hwnd = static_cast<HWND>(parent_window->GetNativeObject());
    if (explicit_hwnd && IsWindow(explicit_hwnd)) {
      return explicit_hwnd;
    }
  }
  HWND active = GetActiveWindow();
  if (active && IsWindow(active)) {
    return active;
  }
  HWND fg = GetForegroundWindow();
  if (fg && IsWindow(fg)) {
    DWORD fg_pid = 0;
    GetWindowThreadProcessId(fg, &fg_pid);
    if (fg_pid == GetCurrentProcessId()) {
      return fg;
    }
  }
  return FindProcessVisibleWindow();
}

std::wstring NormalizeWindowsPath(const std::string& raw_path) {
  std::string local = file_io::UriToLocalPathIfFileScheme(raw_path);
  std::replace(local.begin(), local.end(), '/', '\\');
  std::wstring wide = StringToWString(local);
  if (wide.empty()) {
    return {};
  }
  wchar_t full[32768];
  const DWORD n = GetFullPathNameW(wide.c_str(), 32768, full, nullptr);
  if (n > 0 && n < 32768) {
    return std::wstring(full, n);
  }
  return wide;
}

// STA-only registration handle: created, revoked, and cleared strictly on the UI thread
// so MTA completion callbacks never touch or release an STA-bound DataTransferManager.
struct StaDataRequestedRegistration {
  DT::DataTransferManager dtm{nullptr};
  winrt::event_token token{};
  bool registered = false;

  void RevokeAndClearOnUiThread() {
    if (registered && dtm) {
      try {
        dtm.DataRequested(token);
      } catch (...) {
      }
      registered = false;
    }
    dtm = nullptr;
  }
};

struct WindowsShareSession : std::enable_shared_from_this<WindowsShareSession> {
  std::atomic<bool> settled{false};
  std::function<void(const ShareResult&)> callback;
  std::string temp_image_path;

  void CleanupTempFile() {
    if (!temp_image_path.empty()) {
      std::error_code ec;
      std::filesystem::remove(std::filesystem::u8path(temp_image_path), ec);
      temp_image_path.clear();
    }
  }

  void Settle(ShareResult result) {
    bool expected = false;
    if (!settled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
      return;
    }
    CleanupTempFile();
    auto cb = std::move(callback);
    DeliverShareResult(std::move(cb), std::move(result));
  }
};

// Asynchronously resolves `paths` into StorageFiles using AsyncOperation::Completed
// without ever calling `.get()` on the STA thread.
void ResolveStorageFilesAsync(
    const std::vector<std::wstring>& paths,
    size_t index,
    const std::shared_ptr<std::vector<Storage::IStorageItem>>& accumulated,
    std::function<void(bool ok, std::string error)> on_done) {
  if (index >= paths.size()) {
    on_done(true, {});
    return;
  }
  try {
    auto op = Storage::StorageFile::GetFileFromPathAsync(winrt::hstring(paths[index]));
    op.Completed([paths, index, accumulated, on_done = std::move(on_done)](
                     Foundation::IAsyncOperation<Storage::StorageFile> const& async_op,
                     Foundation::AsyncStatus status) mutable {
      if (status != Foundation::AsyncStatus::Completed) {
        on_done(false, "Failed to open file for Windows sharing");
        return;
      }
      try {
        Storage::StorageFile file = async_op.GetResults();
        if (!file) {
          on_done(false, "StorageFile::GetFileFromPathAsync returned null");
          return;
        }
        accumulated->push_back(file);
        ResolveStorageFilesAsync(paths, index + 1, accumulated, std::move(on_done));
      } catch (const winrt::hresult_error& e) {
        on_done(false, "Failed to resolve share file: " + winrt::to_string(e.message()));
      } catch (...) {
        on_done(false, "Failed to resolve share file");
      }
    });
  } catch (const winrt::hresult_error& e) {
    on_done(false, "StorageFile::GetFileFromPathAsync failed: " + winrt::to_string(e.message()));
  } catch (...) {
    on_done(false, "StorageFile::GetFileFromPathAsync failed");
  }
}

void PresentShareUiOnUiThread(ShareContent content,
                              std::function<void(const ShareResult&)> callback) {
  auto session = std::make_shared<WindowsShareSession>();
  session->callback = std::move(callback);

  HWND hwnd = ResolveShareHwnd(content.parent_window);
  if (!hwnd || !IsWindow(hwnd)) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "No active HWND available to present the Windows share UI";
    session->Settle(std::move(failed));
    return;
  }

  std::vector<std::wstring> file_wpaths;
  bool has_staged_image = false;
  if (content.image) {
    const std::string share_dir = MakeShareCacheDirectory(GetTempDirectoryUtf8());
    CleanupStaleShareCacheDir(share_dir);
    const std::string png_path = GenerateUniqueShareFilePath(share_dir, "image.png");
    if (png_path.empty() || !content.image->SaveToFile(png_path)) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Failed to encode in-memory image for Windows sharing";
      session->Settle(std::move(failed));
      return;
    }
    session->temp_image_path = png_path;
    file_wpaths.push_back(NormalizeWindowsPath(png_path));
    has_staged_image = true;
  }

  for (const auto& path : content.file_paths) {
    if (path.empty()) {
      continue;
    }
    const std::wstring wpath = NormalizeWindowsPath(path);
    const DWORD attrs = wpath.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Share file not found: " + path;
      session->Settle(std::move(failed));
      return;
    }
    file_wpaths.push_back(wpath);
  }

  auto sta_reg = std::make_shared<StaDataRequestedRegistration>();
  try {
    auto interop =
        winrt::get_activation_factory<DT::DataTransferManager, IDataTransferManagerInterop>();

    DT::DataTransferManager dtm{nullptr};
    winrt::check_hresult(interop->GetForWindow(
        hwnd, winrt::guid_of<DT::DataTransferManager>(), winrt::put_abi(dtm)));
    sta_reg->dtm = dtm;

    const std::string title =
        HasNonEmptyText(content.title) ? *content.title : std::string("Share");
    const std::optional<std::string> text = content.text;
    const std::optional<std::string> url = content.url;

    sta_reg->token = dtm.DataRequested(
        [session, sta_reg, title, text, url, file_wpaths, has_staged_image](
            DT::DataTransferManager const&, DT::DataRequestedEventArgs const& args) {
          // Revoke and drop the STA-bound DataTransferManager right here on the UI thread.
          sta_reg->RevokeAndClearOnUiThread();
          auto request = args.Request();
          auto data = request.Data();
          data.Properties().Title(winrt::to_hstring(title));

          // Observe share lifecycle completion/cancellation on the DataPackage.
          data.ShareCompleted(
              [session](DT::DataPackage const&, DT::ShareCompletedEventArgs const& completed_args) {
                ShareResult result;
                result.status = ShareStatus::Completed;
                try {
                  if (auto target = completed_args.ShareTarget()) {
                    result.chosen_target = winrt::to_string(target.AppUserModelId());
                  }
                } catch (...) {
                }
                session->Settle(std::move(result));
              });
          data.ShareCanceled([session](DT::DataPackage const&, Foundation::IInspectable const&) {
            ShareResult result;
            result.status = ShareStatus::Canceled;
            session->Settle(std::move(result));
          });
          data.Destroyed([session](DT::DataPackage const&, Foundation::IInspectable const&) {
            ShareResult result;
            result.status = ShareStatus::Canceled;
            session->Settle(std::move(result));
          });

          if (HasNonEmptyText(text)) {
            data.SetText(winrt::to_hstring(*text));
          }

          if (HasNonEmptyText(url)) {
            bool set_as_link = false;
            try {
              Foundation::Uri uri(winrt::to_hstring(*url));
              data.SetWebLink(uri);
              set_as_link = true;
            } catch (...) {
              set_as_link = false;
            }
            if (!set_as_link) {
              data.SetText(winrt::to_hstring(CombineTextAndUrl(text, url)));
            }
          }

          if (!file_wpaths.empty()) {
            // Take a WinRT deferral and populate files asynchronously without
            // blocking the STA thread with `.get()`.
            DT::DataRequestDeferral deferral = request.GetDeferral();
            auto items = std::make_shared<std::vector<Storage::IStorageItem>>();
            items->reserve(file_wpaths.size());
            ResolveStorageFilesAsync(
                file_wpaths, 0, items,
                [session, request, data, deferral, items, has_staged_image](
                    bool ok, std::string error) mutable {
                  if (!ok) {
                    try {
                      request.FailWithDisplayText(winrt::to_hstring(error));
                    } catch (...) {
                    }
                    deferral.Complete();
                    ShareResult failed;
                    failed.status = ShareStatus::Failed;
                    failed.error_message = std::move(error);
                    session->Settle(std::move(failed));
                    return;
                  }
                  try {
                    if (has_staged_image && !items->empty()) {
                      if (auto img_file = items->front().try_as<Storage::StorageFile>()) {
                        data.SetBitmap(Streams::RandomAccessStreamReference::CreateFromFile(
                            img_file));
                      }
                    }
                    auto vec = winrt::single_threaded_vector<Storage::IStorageItem>(
                        std::move(*items));
                    data.SetStorageItems(vec, true);
                  } catch (const winrt::hresult_error& e) {
                    const std::string msg =
                        "Failed to attach files to DataPackage: " + winrt::to_string(e.message());
                    try {
                      request.FailWithDisplayText(winrt::to_hstring(msg));
                    } catch (...) {
                    }
                    deferral.Complete();
                    ShareResult failed;
                    failed.status = ShareStatus::Failed;
                    failed.error_message = msg;
                    session->Settle(std::move(failed));
                    return;
                  }
                  deferral.Complete();
                });
          }
        });
    sta_reg->registered = true;

    winrt::check_hresult(interop->ShowShareUIForWindow(hwnd));
  } catch (const winrt::hresult_error& e) {
    sta_reg->RevokeAndClearOnUiThread();
    NATIVEAPI_LOG_WARN("ShareManager",
                       "Windows ShowShareUIForWindow failed: " << winrt::to_string(e.message()));
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Windows share UI failed: " + winrt::to_string(e.message());
    session->Settle(std::move(failed));
  } catch (const std::exception& e) {
    sta_reg->RevokeAndClearOnUiThread();
    NATIVEAPI_LOG_WARN("ShareManager", "Windows share failed: " << e.what());
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = e.what();
    session->Settle(std::move(failed));
  } catch (...) {
    sta_reg->RevokeAndClearOnUiThread();
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Unknown error presenting Windows share UI";
    session->Settle(std::move(failed));
  }
}

}  // namespace

bool PlatformIsSupported() { return true; }

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback) {
  (void)anchor_rect;
  auto content_copy = content;
  auto cb_shared =
      std::make_shared<std::function<void(const ShareResult&)>>(std::move(callback));

  DWORD target_tid = 0;
  if (content_copy.parent_window) {
    HWND hwnd = static_cast<HWND>(content_copy.parent_window->GetNativeObject());
    if (hwnd && IsWindow(hwnd)) {
      target_tid = GetWindowThreadProcessId(hwnd, nullptr);
    }
  }
  if (target_tid == 0) {
    target_tid = detail::FindUiThreadId();
  }

  if (target_tid != 0 && target_tid != GetCurrentThreadId()) {
    if (detail::PostToThread(target_tid,
                             [content_copy = std::move(content_copy), cb_shared]() mutable {
                               PresentShareUiOnUiThread(std::move(content_copy),
                                                        std::move(*cb_shared));
                             })) {
      return;
    }
  }

  if (IsMainThread()) {
    PresentShareUiOnUiThread(std::move(content_copy), std::move(*cb_shared));
    return;
  }

  if (!RunOnMainThread([content_copy = std::move(content_copy), cb_shared]() mutable {
        PresentShareUiOnUiThread(std::move(content_copy), std::move(*cb_shared));
      })) {
    PresentShareUiOnUiThread(std::move(content_copy), std::move(*cb_shared));
  }
}

}  // namespace nativeapi::share_internal
