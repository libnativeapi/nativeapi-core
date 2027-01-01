#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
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
bool IsImageExtension(const std::string& ext) {
  if (ext.size() < 2 || ext[0] != '.')
    return false;
  std::string lower = ext;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower == ".png" || lower == ".jpg" || lower == ".jpeg" || lower == ".webp" ||
         lower == ".gif" || lower == ".bmp" || lower == ".heic" || lower == ".heif" ||
         lower == ".avif" || lower == ".tif" || lower == ".tiff" || lower == ".svg" ||
         lower == ".ico";
}
bool AreAllImageExtensions(const std::vector<std::string>& extensions) {
  if (extensions.empty())
    return false;
  for (const auto& ext : extensions) {
    if (!IsImageExtension(ext))
      return false;
  }
  return true;
}
bool HasDocumentViewPicker(napi_env env) {
  napi_value module = nullptr, constructor = nullptr;
  napi_valuetype type = napi_undefined;
  return ohos::js::Module(env, "@ohos.file.picker", module) &&
         ohos::js::Property(env, module, "DocumentViewPicker", constructor) &&
         napi_typeof(env, constructor, &type) == napi_ok && type == napi_function;
}
bool LoadPhotoViewPicker(napi_env env, napi_value& module_out, napi_value& constructor_out) {
  const char* candidates[] = {"@ohos.file.photoAccessHelper", "@ohos.file.picker"};
  for (const char* name : candidates) {
    napi_value module = nullptr, constructor = nullptr;
    napi_valuetype type = napi_undefined;
    if (ohos::js::Module(env, name, module) &&
        ohos::js::Property(env, module, "PhotoViewPicker", constructor) &&
        napi_typeof(env, constructor, &type) == napi_ok && type == napi_function) {
      module_out = module;
      constructor_out = constructor;
      return true;
    }
  }
  return false;
}
bool HasPhotoViewPicker(napi_env env) {
  napi_value module = nullptr, constructor = nullptr;
  return LoadPhotoViewPicker(env, module, constructor);
}
struct PickSession : std::enable_shared_from_this<PickSession> {
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false;
  FileDialogResult result = FileDialogResult::Failed;
  std::vector<std::string> paths;
  std::string error;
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
    // Called on the owning UI thread, before waking the worker or invoking the
    // async completion callback. Late SDK results retain this session but never
    // reference a destroyed FileDialog or its PIMPL.
    std::function<void(FileDialogResult, std::vector<std::string>, std::string)> finish_cb;
    std::vector<std::string> callback_paths;
    std::string callback_error;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (done)
        return;
    }
    if (cleanup_hook) {
      cleanup_hook = false;
      napi_remove_env_cleanup_hook(env, Cleanup, this);
    }
    if (picker) {
      auto reference = picker;
      picker = nullptr;
      napi_delete_reference(env, reference);
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (done)
        return;
      result = value;
      paths = std::move(selected);
      error = std::move(failure);
      done = true;
      finish_cb = std::move(on_finish);
      on_finish = {};
      if (finish_cb) {
        callback_paths = paths;
        callback_error = error;
      }
    }
    changed.notify_all();
    if (finish_cb) {
      finish_cb(value, std::move(callback_paths), std::move(callback_error));
    }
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
      // API 26's native bridge uses numeric zero for success, while the public
      // AsyncCallback type also permits the usual null/undefined error value.
      bool empty_array = false;
      uint32_t returned_count = 0;
      if (count >= 2 && napi_is_array(env, args[1], &empty_array) == napi_ok && empty_array)
        empty_array =
            napi_get_array_length(env, args[1], &returned_count) == napi_ok && returned_count == 0;
      if (type == napi_number && numeric_error == -1 && empty_array) {
        // Native DocumentViewPicker reports user dismissal as status -1 with
        // an empty URI array, rather than a BusinessError object.
        self->Finish(FileDialogResult::Cancelled, {}, {});
      } else if (type != napi_undefined && !is_null && !numeric_success) {
        napi_value code_value = nullptr;
        int32_t code = 0;
        if (type == napi_number)
          napi_get_value_int32(env, args[0], &code);
        else if (ohos::js::Property(env, args[0], "code", code_value))
          napi_get_value_int32(env, code_value, &code);
        auto message = ohos::js::StringProperty(env, args[0], "message");
        NATIVEAPI_LOG_WARN("FileDialog",
                           "System document picker failed (" << code << "): " << message);
        self->Finish(FileDialogResult::Failed, {},
                     "System document picker failed (" + std::to_string(code) + "): " + message);
      } else {
        bool array = false;
        uint32_t length = 0;
        if (count < 2 || napi_is_array(env, args[1], &array) != napi_ok || !array ||
            napi_get_array_length(env, args[1], &length) != napi_ok ||
            (!self->multiple && length > 1)) {
          self->Finish(FileDialogResult::Failed, {}, "Invalid system picker result");
        } else {
          std::vector<std::string> selected;
          bool valid = true;
          for (uint32_t i = 0; i < length; ++i) {
            napi_value value = nullptr;
            if (napi_get_element(env, args[1], i, &value) != napi_ok) {
              valid = false;
              break;
            }
            auto uri = ohos::js::String(env, value);
            if (uri.empty() || uri.find('\0') != uri.npos) {
              valid = false;
              break;
            }
            selected.push_back(std::move(uri));
          }
          if (!valid)
            self->Finish(FileDialogResult::Failed, {}, "Invalid document URI from system picker");
          else {
            const auto result =
                selected.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
            self->Finish(result, std::move(selected), {});
          }
        }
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
  bool StartPhotoPicker(napi_env environment, FileDialogMode mode) {
    env = environment;
    multiple = mode == FileDialogMode::OpenFiles;
    napi_value module = nullptr, constructor = nullptr, instance = nullptr, options = nullptr;
    napi_value promise = nullptr;
    if (!LoadPhotoViewPicker(env, module, constructor))
      return false;
    if (napi_new_instance(env, constructor, 0, nullptr, &instance) != napi_ok ||
        napi_create_object(env, &options) != napi_ok ||
        napi_create_reference(env, instance, 1, &picker) != napi_ok) {
      ohos::js::ClearException(env);
      return false;
    }
    bool configured = true;
    napi_value mime_types = nullptr, image_type = nullptr;
    if (ohos::js::Property(env, module, "PhotoViewMIMETypes", mime_types) &&
        ohos::js::Property(env, mime_types, "IMAGE_TYPE", image_type) && image_type) {
      configured &= Set(env, options, "MIMEType", image_type);
    } else {
      configured &= Set(env, options, "MIMEType", Text(env, "image/*"));
    }
    if (!multiple)
      configured &= Set(env, options, "maxSelectNumber", ohos::js::Number(env, 1));
    if (!configured || !ohos::js::Call(env, instance, "select", {options}, promise) ||
        !ohos::js::IsPromise(env, promise)) {
      ohos::js::ClearException(env);
      return false;
    }
    auto self = shared_from_this();
    const bool attached = ohos::AttachPromiseCallbacks(
        env, promise,
        [self](napi_env callback_env, napi_value value) {
          napi_value uris = nullptr;
          bool is_array = false;
          uint32_t length = 0;
          if (!ohos::js::Property(callback_env, value, "photoUris", uris) ||
              napi_is_array(callback_env, uris, &is_array) != napi_ok || !is_array ||
              napi_get_array_length(callback_env, uris, &length) != napi_ok ||
              (!self->multiple && length > 1)) {
            self->Finish(FileDialogResult::Failed, {}, "Invalid photo picker result");
            return;
          }
          std::vector<std::string> selected;
          for (uint32_t i = 0; i < length; ++i) {
            napi_value element = nullptr;
            if (napi_get_element(callback_env, uris, i, &element) != napi_ok) {
              self->Finish(FileDialogResult::Failed, {}, "Invalid photo URI from system picker");
              return;
            }
            auto uri = ohos::js::String(callback_env, element);
            if (uri.empty() || uri.find('\0') != uri.npos) {
              self->Finish(FileDialogResult::Failed, {}, "Invalid photo URI from system picker");
              return;
            }
            selected.push_back(std::move(uri));
          }
          const auto result =
              selected.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
          self->Finish(result, std::move(selected), {});
        },
        [self](napi_env callback_env, napi_value reason) {
          int32_t code = 0;
          (void)ohos::js::ErrorCode(callback_env, reason, code);
          const auto message = ohos::js::ErrorMessage(callback_env, reason);
          NATIVEAPI_LOG_WARN("FileDialog",
                             "System photo picker failed (" << code << "): " << message);
          self->Finish(FileDialogResult::Failed, {},
                       "System photo picker failed (" + std::to_string(code) + "): " + message);
        },
        [self]() {
          self->Finish(FileDialogResult::Failed, {}, "Picker UI environment was destroyed");
        });
    if (!attached) {
      return false;
    }
    return true;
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
    napi_value callback = nullptr, returned = nullptr;
    if (!ohos::js::Module(env, "@ohos.file.picker", module) ||
        !ohos::js::Property(env, module, "DocumentViewPicker", constructor)) {
      if ((mode == FileDialogMode::OpenFile || mode == FileDialogMode::OpenFiles) &&
          (extensions.empty() || AreAllImageExtensions(extensions))) {
        return StartPhotoPicker(environment, mode);
      }
      return false;
    }
    napi_status constructed = napi_generic_failure;
    if (window) {
      napi_value arguments[] = {context, window};
      constructed = napi_new_instance(env, constructor, 2, arguments, &instance);
    } else {
      napi_value arguments[] = {context};
      constructed = napi_new_instance(env, constructor, 1, arguments, &instance);
    }
    if (constructed != napi_ok || napi_create_object(env, &options) != napi_ok ||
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
      // Leave the multiple-selection limit to the system provider.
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
        // The SDK array represents alternative filter choices. One comma-joined
        // choice preserves nativeapi's union of allowed file extensions.
        configured &= Set(env, options, "fileSuffixFilters", Strings(env, {filter}));
      }
    }
    if (!configured || napi_add_env_cleanup_hook(env, Cleanup, this) != napi_ok)
      return false;
    cleanup_hook = true;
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
    const char* method = mode == FileDialogMode::SaveFile ? "save" : "select";
    if (!ohos::js::Call(env, instance, method, {options, callback}, returned)) {
      NATIVEAPI_LOG_ERROR("FileDialog", "DocumentViewPicker." << method << " failed");
      return false;
    }
    return true;
  }
};

bool StartSessionOnUiThread(const std::shared_ptr<PickSession>& session,
                            const std::shared_ptr<Window>& explicit_parent,
                            FileDialogMode mode,
                            const std::vector<std::string>& extensions,
                            const std::string& suggested_name) {
  bool submitted = false;
  if (explicit_parent) {
    // An explicitly supplied parent must be an attached, visible OHOS window.
    auto state = ohos::FindWindowState(explicit_parent->GetNativeObject());
    if (state && explicit_parent->IsVisible()) {
      ohos::WithUiContext(explicit_parent, [&] {
        ohos::WithContext([&](napi_env env, napi_value context) {
          submitted = session->Start(env, context, ohos::WindowObject(state), mode, extensions,
                                     suggested_name);
        });
      });
    }
  } else {
    auto owner = WindowManager::GetInstance().GetCurrent();
    auto state = owner ? ohos::FindWindowState(owner->GetNativeObject()) : nullptr;
    if (state && owner->IsVisible()) {
      ohos::WithUiContext(owner, [&] {
        ohos::WithContext([&](napi_env env, napi_value context) {
          submitted = session->Start(env, context, ohos::WindowObject(state), mode, extensions,
                                     suggested_name);
        });
      });
    } else {
      // ArkTS-hosted apps without a registered nativeapi::Window can still launch
      // DocumentViewPicker(context) or PhotoViewPicker directly with the attached context.
      ohos::WithContext([&](napi_env env, napi_value context) {
        submitted = session->Start(env, context, nullptr, mode, extensions, suggested_name);
      });
    }
  }
  if (!submitted) {
    session->Finish(
        FileDialogResult::Failed, {},
        "Cannot start system picker: missing host/context, invalid parent or SDK failure");
  }
  return submitted;
}
}  // namespace

bool FileDialog::IsSupported() {
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value) {
    supported = HasDocumentViewPicker(env) || HasPhotoViewPicker(env);
  });
  return supported;
}
bool FileDialog::IsModeSupported(FileDialogMode mode) {
  if (mode < FileDialogMode::OpenFile || mode > FileDialogMode::SelectFolders)
    return false;
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value) {
    if (HasDocumentViewPicker(env)) {
      supported = true;
    } else if (mode == FileDialogMode::OpenFile || mode == FileDialogMode::OpenFiles) {
      supported = HasPhotoViewPicker(env);
    }
  });
  return supported;
}
FileDialog::Impl::~Impl() {
  alive->store(false, std::memory_order_release);
  std::function<void(bool)> pending_cb;
  if (ohos_anchor) {
    std::lock_guard<std::mutex> lock(ohos_anchor->mutex);
    ohos_anchor->impl = nullptr;
    pending_cb = std::move(ohos_anchor->pending_callback);
    ohos_anchor->pending_callback = {};
  }
  if (pending_cb) {
    pending_cb(false);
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
  if (!FileDialog::IsModeSupported(mode)) {
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      opening = false;
      open = false;
      result = FileDialog::IsSupported() ? FileDialogResult::Failed : FileDialogResult::Unsupported;
      error = FileDialog::IsSupported()
                  ? "The requested file dialog mode is not supported on this platform"
                  : "File dialogs are not supported on this platform";
    }
    if (callback)
      callback(false);
    return;
  }
  for (const auto& extension : extensions) {
    if (extension.find(',') != extension.npos) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "The system picker cannot represent a literal comma inside a file extension";
      }
      if (callback)
        callback(false);
      return;
    }
  }

  std::shared_ptr<OhosAsyncAnchor> anchor;
  std::shared_ptr<Window> captured_parent;
  FileDialogMode captured_mode;
  std::vector<std::string> captured_extensions;
  std::string captured_name;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!ohos_anchor) {
      ohos_anchor = std::make_shared<OhosAsyncAnchor>();
    }
    anchor = ohos_anchor;
    captured_parent = parent;
    captured_mode = mode;
    captured_extensions = extensions;
    captured_name = suggested_name;
    open = true;
  }
  {
    std::lock_guard<std::mutex> lock(anchor->mutex);
    anchor->impl = this;
    anchor->pending_callback = std::move(callback);
  }

  auto session = std::make_shared<PickSession>();
  session->on_finish = [anchor](FileDialogResult final_result,
                                std::vector<std::string> selected_paths,
                                std::string error_message) {
    std::function<void(bool)> cb;
    {
      std::lock_guard<std::mutex> lock(anchor->mutex);
      if (anchor->impl) {
        std::lock_guard<std::mutex> state_lock(anchor->impl->state_mutex);
        anchor->impl->result = final_result;
        anchor->impl->paths = std::move(selected_paths);
        anchor->impl->error = std::move(error_message);
        anchor->impl->opening = false;
        anchor->impl->open = false;
      }
      cb = std::move(anchor->pending_callback);
      anchor->pending_callback = {};
    }
    if (cb) {
      cb(final_result == FileDialogResult::Accepted);
    }
  };

  auto launch = [session, captured_parent, captured_mode, captured_extensions, captured_name]() {
    (void)StartSessionOnUiThread(session, captured_parent, captured_mode, captured_extensions,
                                 captured_name);
  };

  if (IsMainThread()) {
    launch();
    return;
  }
  if (!ohos::Post(std::move(launch))) {
    session->Finish(FileDialogResult::Failed, {},
                    "The ArkTS UI host is not initialized or is shutting down");
  }
}
bool FileDialog::Impl::Close() {
  // DocumentViewPicker exposes no public cancellation operation. Do not resolve
  // the caller as cancelled while a live system picker remains on screen.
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
