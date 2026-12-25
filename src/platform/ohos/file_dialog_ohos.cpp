#include <atomic>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog_impl.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../window_manager.h"
#include "../shared/file_io_common.h"
#include "ohos_arkui.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_uri_stream.h"
#include "ohos_window.h"

namespace nativeapi {
namespace {

napi_value Text(napi_env env, const std::string& text) {
  napi_value value = nullptr;
  napi_create_string_utf8(env, text.data(), text.size(), &value);
  return value;
}

bool Set(napi_env env, napi_value object, const char* name, napi_value value) {
  return value && napi_set_named_property(env, object, name, value) == napi_ok;
}

napi_value Strings(napi_env env, const std::vector<std::string>& values) {
  napi_value array = nullptr;
  if (napi_create_array_with_length(env, values.size(), &array) != napi_ok)
    return nullptr;
  for (size_t i = 0; i < values.size(); ++i)
    if (napi_set_element(env, array, i, Text(env, values[i])) != napi_ok)
      return nullptr;
  return array;
}

struct PickSession : std::enable_shared_from_this<PickSession> {
  std::mutex mutex;
  bool done = false;
  napi_env env = nullptr;
  napi_ref picker = nullptr;
  bool cleanup_hook = false;
  bool multiple = false;
  std::function<void(FileDialogResult, std::vector<std::string>, std::string)> on_finish;

  static void Cleanup(void* data) {
    auto held = static_cast<PickSession*>(data)->shared_from_this();
    held->cleanup_hook = false;
    held->Finish(FileDialogResult::Failed, {}, "Picker UI environment was destroyed");
  }

  void Finish(FileDialogResult value, std::vector<std::string> selected, std::string failure) {
    std::function<void(FileDialogResult, std::vector<std::string>, std::string)> finish_cb;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (done)
        return;
      done = true;
      finish_cb = std::move(on_finish);
    }
    if (cleanup_hook && env) {
      cleanup_hook = false;
      napi_remove_env_cleanup_hook(env, Cleanup, this);
    }
    if (picker && env) {
      auto reference = picker;
      picker = nullptr;
      napi_delete_reference(env, reference);
    }
    if (finish_cb) {
      finish_cb(value, std::move(selected), std::move(failure));
    }
  }

  void HandleSelectedArray(napi_env env_in, napi_value value) {
    bool is_array = false;
    uint32_t length = 0;
    if (!value || napi_is_array(env_in, value, &is_array) != napi_ok || !is_array ||
        napi_get_array_length(env_in, value, &length) != napi_ok || (!multiple && length > 1)) {
      Finish(FileDialogResult::Failed, {}, "Invalid system picker result");
      return;
    }
    std::vector<std::string> selected;
    selected.reserve(length);
    for (uint32_t i = 0; i < length; ++i) {
      napi_value elem = nullptr;
      if (napi_get_element(env_in, value, i, &elem) != napi_ok) {
        Finish(FileDialogResult::Failed, {}, "Invalid document URI from system picker");
        return;
      }
      auto uri = ohos::js::String(env_in, elem);
      if (uri.empty() || uri.find('\0') != uri.npos) {
        Finish(FileDialogResult::Failed, {}, "Invalid document URI from system picker");
        return;
      }
      selected.push_back(std::move(uri));
    }
    const auto result =
        selected.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
    Finish(result, std::move(selected), {});
  }

  static napi_value Completed(napi_env env, napi_callback_info info) {
    napi_value args[2]{}, ignored = nullptr;
    size_t count = 2;
    void* data = nullptr;
    napi_get_cb_info(env, info, &count, args, nullptr, &data);
    auto self = *static_cast<std::shared_ptr<PickSession>*>(data);
    try {
      napi_valuetype type = napi_undefined;
      napi_value null_value = nullptr;
      bool is_null = false;
      napi_get_null(env, &null_value);
      if (count && args[0]) {
        napi_typeof(env, args[0], &type);
        napi_strict_equals(env, args[0], null_value, &is_null);
      }
      double numeric_error = -1;
      const bool numeric_success = type == napi_number &&
                                   napi_get_value_double(env, args[0], &numeric_error) == napi_ok &&
                                   numeric_error == 0;
      bool empty_array = false;
      uint32_t returned_count = 0;
      if (count >= 2 && napi_is_array(env, args[1], &empty_array) == napi_ok && empty_array)
        empty_array =
            napi_get_array_length(env, args[1], &returned_count) == napi_ok && returned_count == 0;
      if (type == napi_number && numeric_error == -1 && empty_array) {
        self->Finish(FileDialogResult::Cancelled, {}, {});
      } else if (type != napi_undefined && !is_null && !numeric_success) {
        int32_t code = 0;
        (void)ohos::js::ErrorCode(env, args[0], code);
        auto message = ohos::js::ErrorMessage(env, args[0]);
        NATIVEAPI_LOG_WARN("FileDialog",
                           "System document picker failed (" << code << "): " << message);
        self->Finish(FileDialogResult::Failed, {},
                     "System document picker failed (" + std::to_string(code) + "): " + message);
      } else {
        self->HandleSelectedArray(env, count >= 2 ? args[1] : nullptr);
      }
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("FileDialog", "Picker completion callback threw: " << e.what());
      self->Finish(FileDialogResult::Failed, {}, "Could not process the system picker result");
    } catch (...) {
      NATIVEAPI_LOG_ERROR("FileDialog", "Picker completion callback threw an unknown exception");
      self->Finish(FileDialogResult::Failed, {}, "Could not process the system picker result");
    }
    napi_get_undefined(env, &ignored);
    return ignored;
  }

  bool Start(napi_env environment,
             napi_value context,
             napi_value window,
             FileDialogMode mode,
             const std::vector<std::string>& extensions,
             std::string name) {
    env = environment;
    const bool is_folder_mode =
        mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
    multiple = mode == FileDialogMode::OpenFiles || mode == FileDialogMode::SelectFolders;
    napi_value module = nullptr, constructor = nullptr, instance = nullptr, options = nullptr;
    napi_value returned = nullptr;
    if (!ohos::js::Module(env, "@ohos.file.picker", module) ||
        !ohos::js::Property(env, module, "DocumentViewPicker", constructor))
      return false;
    napi_value arguments[] = {context, window};
    if (napi_new_instance(env, constructor, window ? 2 : 1, arguments, &instance) != napi_ok ||
        napi_create_object(env, &options) != napi_ok ||
        napi_create_reference(env, instance, 1, &picker) != napi_ok) {
      ohos::js::ClearException(env);
      return false;
    }
    bool configured = true;
    if (mode == FileDialogMode::SaveFile) {
      if (name.empty())
        name = "Untitled";
      if (!extensions.empty() && name.find('.') == name.npos)
        name += extensions.front();
      configured &= Set(env, options, "newFileNames", Strings(env, {name}));
      if (!extensions.empty())
        configured &= Set(env, options, "fileSuffixChoices", Strings(env, extensions));
    } else {
      if (!multiple)
        configured &= Set(env, options, "maxSelectNumber", ohos::js::Number(env, 1));
      configured &= Set(env, options, "selectMode",
                        ohos::js::Number(env, is_folder_mode ? 1 : 0));
      if (!extensions.empty() && !is_folder_mode) {
        std::string filter;
        for (const auto& ext : extensions) {
          if (ext == "*") {
            filter = ".*";
            break;
          }
          if (!filter.empty())
            filter += ',';
          filter += ext;
        }
        configured &= Set(env, options, "fileSuffixFilters", Strings(env, {filter}));
      }
    }
    if (!configured || napi_add_env_cleanup_hook(env, Cleanup, this) != napi_ok)
      return false;
    cleanup_hook = true;

    const char* method = mode == FileDialogMode::SaveFile ? "save" : "select";

    // Prefer the Promise overload wired through ohos::AttachPromiseCallbacks so
    // non-blocking UI-thread invocation automatically handles Ability/env teardown.
    if (ohos::js::Call(env, instance, method, {options}, returned) &&
        ohos::js::IsPromise(env, returned)) {
      auto self = shared_from_this();
      if (ohos::AttachPromiseCallbacks(
              env, returned,
              [self](napi_env cb_env, napi_value value) {
                self->HandleSelectedArray(cb_env, value);
              },
              [self](napi_env cb_env, napi_value err) {
                int32_t code = 0;
                const bool has_code = ohos::js::ErrorCode(cb_env, err, code);
                const std::string msg = ohos::js::ErrorMessage(cb_env, err);
                if (has_code && code == -1) {
                  self->Finish(FileDialogResult::Cancelled, {}, {});
                } else {
                  NATIVEAPI_LOG_WARN("FileDialog",
                                     "DocumentViewPicker rejected (" << code << "): " << msg);
                  self->Finish(FileDialogResult::Failed, {},
                               "System document picker failed (" + std::to_string(code) +
                                   "): " + msg);
                }
              },
              [self]() {
                self->Finish(FileDialogResult::Failed, {},
                             "Picker UI environment or context was detached");
              })) {
        return true;
      }
    }

    // Fallback to AsyncCallback overload for SDK bridges that do not return a Promise.
    napi_value callback = nullptr;
    auto* holder = new std::shared_ptr<PickSession>(shared_from_this());
    if (napi_create_function(env, "nativeapi.filePicker", NAPI_AUTO_LENGTH, Completed, holder,
                             &callback) != napi_ok) {
      delete holder;
      return false;
    }
    if (napi_add_finalizer(
            env, callback, holder,
            [](napi_env, void* data, void*) {
              delete static_cast<std::shared_ptr<PickSession>*>(data);
            },
            nullptr, nullptr) != napi_ok) {
      delete holder;
      return false;
    }
    if (!ohos::js::Call(env, instance, method, {options, callback}, returned)) {
      NATIVEAPI_LOG_ERROR("FileDialog", "DocumentViewPicker." << method << " failed");
      return false;
    }
    return true;
  }
};

}  // namespace

bool FileDialog::IsSupported() {
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value) {
    napi_value module = nullptr, constructor = nullptr;
    napi_valuetype type;
    supported = ohos::js::Module(env, "@ohos.file.picker", module) &&
                ohos::js::Property(env, module, "DocumentViewPicker", constructor) &&
                napi_typeof(env, constructor, &type) == napi_ok && type == napi_function;
  });
  return supported;
}

bool FileDialog::IsModeSupported(FileDialogMode mode) {
  return mode >= FileDialogMode::OpenFile && mode <= FileDialogMode::SelectFolders &&
         IsSupported();
}

FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
}

bool FileDialog::Impl::Open() {
  if (IsMainThread()) {
    error = "Open the system picker from a worker or use OpenAsync() on the ArkTS UI thread";
    result = FileDialogResult::Failed;
    return false;
  }
  std::mutex wait_mutex;
  std::condition_variable cv;
  bool done = false;
  OpenAsync([&](bool) {
    std::lock_guard<std::mutex> lock(wait_mutex);
    done = true;
    cv.notify_all();
  });
  std::unique_lock<std::mutex> lock(wait_mutex);
  cv.wait(lock, [&] { return done; });
  return result == FileDialogResult::Accepted || result == FileDialogResult::Cancelled;
}

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto alive_token = alive;
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

  {
    std::lock_guard<std::mutex> lock(state_mutex);
    for (const auto& extension : extensions) {
      if (extension.find(',') != extension.npos) {
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "The system picker cannot represent a literal comma inside a file extension";
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
    }
  }

  auto launch = [this, alive_token, cb_shared]() {
    if (!alive_token->load(std::memory_order_acquire)) {
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    FileDialogMode local_mode;
    std::shared_ptr<Window> local_parent;
    std::vector<std::string> local_extensions;
    std::string local_suggested;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      local_mode = mode;
      local_parent = parent;
      local_extensions = extensions;
      local_suggested = suggested_name;
      open = true;
    }

    auto session = std::make_shared<PickSession>();
    session->on_finish = [this, alive_token, cb_shared](FileDialogResult final_result,
                                                        std::vector<std::string> selected_uris,
                                                        std::string failure) {
      bool accepted = false;
      if (alive_token->load(std::memory_order_acquire)) {
        std::vector<FileDialogSelectedFile> entries;
        if (final_result == FileDialogResult::Accepted) {
          entries.reserve(selected_uris.size());
          for (const auto& uri : selected_uris) {
            FileDialogSelectedFile f;
            f.name = file_io::ExtractDisplayName(uri);
            f.mime_type = file_io::InferMimeTypeFromName(f.name);
            f.byte_size = -1;
            entries.push_back(std::move(f));
          }
          accepted = true;
        }
        std::lock_guard<std::mutex> lock(state_mutex);
        open = false;
        opening = false;
        result = final_result;
        paths = std::move(selected_uris);
        selected_files = std::move(entries);
        error = std::move(failure);
      }
      if (*cb_shared) (*cb_shared)(accepted);
    };

    bool submitted = false;
    auto owner = local_parent ? local_parent : WindowManager::GetInstance().GetCurrent();
    auto state = owner ? ohos::FindWindowState(owner->GetNativeObject()) : nullptr;
    if (state && owner->IsVisible()) {
      ohos::WithUiContext(owner, [&] {
        ohos::WithContext([&](napi_env env, napi_value context) {
          submitted = session->Start(env, context, ohos::WindowObject(state), local_mode,
                                     local_extensions, local_suggested);
        });
      });
    } else {
      ohos::WithContext([&](napi_env env, napi_value context) {
        submitted = session->Start(env, context, nullptr, local_mode, local_extensions,
                                   local_suggested);
      });
    }

    if (!submitted) {
      session->Finish(
          FileDialogResult::Failed, {},
          "Cannot start system picker: missing host/context, invalid parent or SDK failure");
    }
  };

  if (IsMainThread()) {
    launch();
  } else if (!ohos::Post(std::move(launch))) {
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      opening = false;
      open = false;
      result = FileDialogResult::Failed;
      error = "The ArkTS UI host is not initialized or is shutting down";
    }
    if (*cb_shared) (*cb_shared)(false);
  }
}

bool FileDialog::Impl::Close() {
  return false;
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::string uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) return -1;
    if (index < selected_files.size() && selected_files[index].byte_size >= 0) {
      return selected_files[index].byte_size;
    }
    if (index >= paths.size()) return -1;
    uri = paths[index];
  }
  return ohos::QueryUriSize(uri);
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::string uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || index >= paths.size()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    uri = paths[index];
  }

  std::thread([uri, dst = destination_path, cb = std::move(callback)]() mutable {
    bool ok = false;
    if (ohos::IsVirtualDocumentUri(uri)) {
      int dup_fd = -1;
      if (ohos::OpenUriAsDupFd(uri, false, dup_fd)) {
        ok = (file_io::StreamCopyPosixFdToPath(dup_fd, dst) == FileReadTextStatus::Ok);
        ::close(dup_fd);
      }
    } else {
      ok = (file_io::StreamCopyPosixFile(uri, dst) == FileReadTextStatus::Ok);
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string& source_path,
                                                   std::function<void(bool)> callback) const {
  std::string dst_uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || paths.empty()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    dst_uri = paths.front();
  }

  std::thread([src = source_path, dst_uri, cb = std::move(callback)]() mutable {
    bool ok = false;
    if (ohos::IsVirtualDocumentUri(dst_uri)) {
      int dup_fd = -1;
      if (ohos::OpenUriAsDupFd(dst_uri, true, dup_fd)) {
        ok = (file_io::StreamCopyPosixPathToFd(src, dup_fd) == FileReadTextStatus::Ok);
        ::close(dup_fd);
      }
    } else {
      ok = (file_io::StreamCopyPosixFile(src, dst_uri) == FileReadTextStatus::Ok);
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

}  // namespace nativeapi
