#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../share_manager_impl.h"
#include "ohos_file_uri.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi::share_internal {
namespace {

bool SetNamed(napi_env env, napi_value obj, const char* name, napi_value value) {
  return obj && value && napi_set_named_property(env, obj, name, value) == napi_ok;
}

napi_value LoadSystemShareModule(napi_env env) {
  napi_value mod = nullptr;
  if (ohos::js::Module(env, "@hms.collaboration.systemShare", mod) && mod) {
    return mod;
  }
  napi_value kit = nullptr;
  if (ohos::js::Module(env, "@kit.ShareKit", kit) && kit) {
    napi_value sub = nullptr;
    if (ohos::js::Property(env, kit, "systemShare", sub) && sub) {
      return sub;
    }
    return kit;
  }
  return nullptr;
}

napi_value LoadUtdModule(napi_env env) {
  napi_value mod = nullptr;
  if (ohos::js::Module(env, "@ohos.data.uniformTypeDescriptor", mod) && mod) {
    return mod;
  }
  napi_value kit = nullptr;
  if (ohos::js::Module(env, "@kit.ArkData", kit) && kit) {
    napi_value sub = nullptr;
    if (ohos::js::Property(env, kit, "uniformTypeDescriptor", sub) && sub) {
      return sub;
    }
  }
  return nullptr;
}

std::string ResolveUtdForFile(napi_env env,
                              napi_value utd_mod,
                              const std::string& path_or_uri,
                              const std::string& explicit_mime) {
  if (utd_mod) {
    if (!explicit_mime.empty()) {
      napi_value out = nullptr;
      napi_value arg = ohos::js::CreateString(env, explicit_mime);
      if (arg && ohos::js::Call(env, utd_mod, "getUniformDataTypeByMIMEType", {arg}, out)) {
        std::string resolved = ohos::js::String(env, out);
        if (!resolved.empty()) {
          return resolved;
        }
      }
    }
    const std::string name = file_io::ExtractDisplayName(path_or_uri);
    const size_t dot = name.rfind('.');
    if (dot != std::string::npos && dot + 1 < name.size()) {
      const std::string ext = name.substr(dot);  // e.g. ".pdf"
      napi_value out = nullptr;
      napi_value arg = ohos::js::CreateString(env, ext);
      if (arg &&
          ohos::js::Call(env, utd_mod, "getUniformDataTypeByFilenameExtension", {arg}, out)) {
        std::string resolved = ohos::js::String(env, out);
        if (!resolved.empty()) {
          return resolved;
        }
      }
    }
    const std::string inferred_mime = file_io::InferMimeTypeFromName(name);
    if (!inferred_mime.empty()) {
      napi_value out = nullptr;
      napi_value arg = ohos::js::CreateString(env, inferred_mime);
      if (arg && ohos::js::Call(env, utd_mod, "getUniformDataTypeByMIMEType", {arg}, out)) {
        std::string resolved = ohos::js::String(env, out);
        if (!resolved.empty()) {
          return resolved;
        }
      }
    }
  }
  const std::string inferred =
      explicit_mime.empty() ? file_io::InferMimeTypeFromName(path_or_uri) : explicit_mime;
  if (inferred == "image/png") return "public.png";
  if (inferred == "image/jpeg") return "public.jpeg";
  if (inferred.rfind("image/", 0) == 0) return "general.image";
  if (inferred == "application/pdf") return "com.adobe.pdf";
  if (inferred.rfind("text/", 0) == 0) return "general.plain-text";
  return "general.file";
}

std::string ResolveOhosFileUri(napi_env env, const std::string& raw_path) {
  if (file_io::StartsWithCaseInsensitive(raw_path, "file://") ||
      file_io::StartsWithCaseInsensitive(raw_path, "datashare://")) {
    return raw_path;
  }
  std::string uri;
  bool is_dir = false;
  if (ohos::LocalPathToUri(raw_path, uri, is_dir) && !is_dir && !uri.empty()) {
    return uri;
  }
  // Fallback to @ohos.file.fileuri / @kit.CoreFileKit getUriFromPath.
  napi_value file_uri_mod = nullptr;
  if (!ohos::js::Module(env, "@ohos.file.fileuri", file_uri_mod)) {
    napi_value kit = nullptr;
    if (ohos::js::Module(env, "@kit.CoreFileKit", kit) && kit) {
      ohos::js::Property(env, kit, "fileUri", file_uri_mod);
    }
  }
  if (file_uri_mod) {
    napi_value arg = ohos::js::CreateString(env, raw_path);
    napi_value out = nullptr;
    if (arg && ohos::js::Call(env, file_uri_mod, "getUriFromPath", {arg}, out)) {
      std::string converted = ohos::js::String(env, out);
      if (!converted.empty()) {
        return converted;
      }
    }
  }
  return {};
}

struct OhosShareSession : std::enable_shared_from_this<OhosShareSession> {
  std::atomic<bool> settled{false};
  std::atomic<uint64_t> cleanup_token{0};
  uint64_t env_generation = 0;
  std::mutex ref_mutex;
  napi_ref controller_ref = nullptr;
  std::string temp_image_path;
  std::function<void(const ShareResult&)> callback;

  void CleanupNativeRefs(bool env_tearing_down) {
    const uint64_t token = cleanup_token.exchange(0, std::memory_order_acq_rel);
    if (token != 0 && !env_tearing_down) {
      ohos::RemoveEnvironmentCleanup(token);
    }

    napi_ref ref_to_delete = nullptr;
    uint64_t expected_gen = 0;
    std::string temp_path;
    {
      std::lock_guard<std::mutex> lock(ref_mutex);
      ref_to_delete = controller_ref;
      controller_ref = nullptr;
      expected_gen = env_generation;
      temp_path = std::move(temp_image_path);
      temp_image_path.clear();
    }

    if (ref_to_delete && !env_tearing_down && expected_gen != 0 &&
        ohos::EnvironmentGeneration() == expected_gen) {
      ohos::WithEnvironment([ref_to_delete, expected_gen](napi_env active_env) {
        if (active_env && ohos::EnvironmentGeneration() == expected_gen) {
          napi_delete_reference(active_env, ref_to_delete);
        }
      });
    }

    if (!temp_path.empty()) {
      std::error_code ec;
      std::filesystem::remove(std::filesystem::u8path(temp_path), ec);
    }
  }

  void Settle(ShareResult result, bool env_tearing_down = false) {
    bool expected = false;
    if (!settled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
      return;
    }
    CleanupNativeRefs(env_tearing_down);
    auto cb = std::move(callback);
    DeliverShareResult(std::move(cb), std::move(result));
  }
};

napi_value OnShareDismiss(napi_env env, napi_callback_info info) {
  void* data = nullptr;
  napi_get_cb_info(env, info, nullptr, nullptr, nullptr, &data);
  if (data) {
    auto* holder = static_cast<std::shared_ptr<OhosShareSession>*>(data);
    if (holder && *holder) {
      ShareResult result;
      result.status = ShareStatus::Completed;
      (*holder)->Settle(std::move(result));
    }
  }
  napi_value undef = nullptr;
  napi_get_undefined(env, &undef);
  return undef;
}

void FinalizeSessionHolder(napi_env, void* finalize_data, void*) {
  delete static_cast<std::shared_ptr<OhosShareSession>*>(finalize_data);
}

void LaunchShareOnOhosUi(ShareContent content,
                         std::optional<Rectangle> anchor_rect,
                         std::function<void(const ShareResult&)> callback) {
  auto session = std::make_shared<OhosShareSession>();
  session->callback = std::move(callback);

  bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
    const uint64_t current_gen = ohos::EnvironmentGeneration();
    {
      std::lock_guard<std::mutex> lock(session->ref_mutex);
      session->env_generation = current_gen;
    }

    napi_value share_mod = LoadSystemShareModule(env);
    if (!share_mod) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "OpenHarmony ShareKit (@hms.collaboration.systemShare) is unavailable";
      session->Settle(std::move(failed));
      return;
    }

    napi_value shared_data_ctor = nullptr;
    napi_value controller_ctor = nullptr;
    if (!ohos::js::Property(env, share_mod, "SharedData", shared_data_ctor) ||
        !ohos::js::Property(env, share_mod, "ShareController", controller_ctor)) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "ShareKit SharedData or ShareController constructor is unavailable";
      session->Settle(std::move(failed));
      return;
    }

    napi_value utd_mod = LoadUtdModule(env);
    std::vector<napi_value> records;
    const std::string title = HasNonEmptyText(content.title) ? *content.title : std::string{};

    auto make_text_record = [&](const std::string& utd_str, const std::string& value,
                                const std::string& desc) -> napi_value {
      napi_value rec = nullptr;
      if (napi_create_object(env, &rec) != napi_ok || !rec) {
        return nullptr;
      }
      SetNamed(env, rec, "utd", ohos::js::CreateString(env, utd_str));
      SetNamed(env, rec, "content", ohos::js::CreateString(env, value));
      if (!title.empty()) {
        SetNamed(env, rec, "title", ohos::js::CreateString(env, title));
      }
      if (!desc.empty()) {
        SetNamed(env, rec, "description", ohos::js::CreateString(env, desc));
      }
      return rec;
    };

    if (HasNonEmptyText(content.url)) {
      const std::string desc = HasNonEmptyText(content.text) ? *content.text : std::string{};
      if (napi_value rec = make_text_record("general.hyperlink", *content.url, desc)) {
        records.push_back(rec);
      }
    } else if (HasNonEmptyText(content.text)) {
      if (napi_value rec = make_text_record("general.plain-text", *content.text, {})) {
        records.push_back(rec);
      }
    }

    if (content.image) {
      std::string cache_dir = ohos::js::StringProperty(env, context, "cacheDir");
      if (cache_dir.empty()) {
        cache_dir = ohos::js::StringProperty(env, context, "tempDir");
      }
      const std::string share_dir = MakeShareCacheDirectory(cache_dir);
      CleanupStaleShareCacheDir(share_dir);
      const std::string png_path = GenerateUniqueShareFilePath(share_dir, "image.png");
      if (png_path.empty() || !content.image->SaveToFile(png_path)) {
        ShareResult failed;
        failed.status = ShareStatus::Failed;
        failed.error_message = "Failed to encode in-memory image for OpenHarmony sharing";
        session->Settle(std::move(failed));
        return;
      }
      {
        std::lock_guard<std::mutex> lock(session->ref_mutex);
        session->temp_image_path = png_path;
      }
      const std::string uri = ResolveOhosFileUri(env, png_path);
      if (uri.empty()) {
        ShareResult failed;
        failed.status = ShareStatus::Failed;
        failed.error_message = "Failed to convert temporary share image path to OpenHarmony URI";
        session->Settle(std::move(failed));
        return;
      }
      napi_value rec = nullptr;
      if (napi_create_object(env, &rec) == napi_ok && rec) {
        const std::string utd =
            ResolveUtdForFile(env, utd_mod, png_path,
                              content.mime_type.empty() ? "image/png" : content.mime_type);
        SetNamed(env, rec, "utd", ohos::js::CreateString(env, utd));
        SetNamed(env, rec, "uri", ohos::js::CreateString(env, uri));
        if (!title.empty()) {
          SetNamed(env, rec, "title", ohos::js::CreateString(env, title));
        }
        records.push_back(rec);
      }
    }

    for (const auto& path : content.file_paths) {
      if (path.empty()) {
        continue;
      }
      const std::string uri = ResolveOhosFileUri(env, path);
      if (uri.empty()) {
        ShareResult failed;
        failed.status = ShareStatus::Failed;
        failed.error_message = "Share file not found or URI conversion failed: " + path;
        session->Settle(std::move(failed));
        return;
      }
      napi_value rec = nullptr;
      if (napi_create_object(env, &rec) == napi_ok && rec) {
        const std::string utd = ResolveUtdForFile(env, utd_mod, path, content.mime_type);
        SetNamed(env, rec, "utd", ohos::js::CreateString(env, utd));
        SetNamed(env, rec, "uri", ohos::js::CreateString(env, uri));
        const std::string rec_title =
            !title.empty() ? title : file_io::ExtractDisplayName(path);
        if (!rec_title.empty()) {
          SetNamed(env, rec, "title", ohos::js::CreateString(env, rec_title));
        }
        records.push_back(rec);
      }
    }

    if (records.empty()) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "No valid ShareKit records could be constructed";
      session->Settle(std::move(failed));
      return;
    }

    napi_value first_record = records.front();
    napi_value shared_data = nullptr;
    if (napi_new_instance(env, shared_data_ctor, 1, &first_record, &shared_data) != napi_ok ||
        !shared_data) {
      ohos::js::ClearException(env);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Failed to construct systemShare.SharedData";
      session->Settle(std::move(failed));
      return;
    }

    for (size_t i = 1; i < records.size(); ++i) {
      napi_value ignored = nullptr;
      ohos::js::Call(env, shared_data, "addRecord", {records[i]}, ignored);
    }

    napi_value controller = nullptr;
    if (napi_new_instance(env, controller_ctor, 1, &shared_data, &controller) != napi_ok ||
        !controller) {
      ohos::js::ClearException(env);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Failed to construct systemShare.ShareController";
      session->Settle(std::move(failed));
      return;
    }

    napi_ref created_ref = nullptr;
    if (napi_create_reference(env, controller, 1, &created_ref) != napi_ok || !created_ref) {
      ohos::js::ClearException(env);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Failed to retain ShareController reference";
      session->Settle(std::move(failed));
      return;
    }
    {
      std::lock_guard<std::mutex> lock(session->ref_mutex);
      session->controller_ref = created_ref;
    }

    if (current_gen != 0) {
      std::weak_ptr<OhosShareSession> weak_session = session;
      const uint64_t token = ohos::AddEnvironmentCleanup(current_gen, [weak_session]() {
        if (auto live = weak_session.lock()) {
          ShareResult failed;
          failed.status = ShareStatus::Failed;
          failed.error_message =
              "OpenHarmony UI environment was destroyed before share completed";
          live->Settle(std::move(failed), /*env_tearing_down=*/true);
        }
      });
      if (token != 0) {
        session->cleanup_token.store(token, std::memory_order_release);
      }
    }

    // Build ShareControllerOptions: previewMode DETAIL (1), selectionMode SINGLE (0),
    // and optional anchor rect for 2in1 / MatePad.
    napi_value options = nullptr;
    if (napi_create_object(env, &options) == napi_ok && options) {
      napi_value preview_mode = nullptr;
      napi_value preview_enum = nullptr;
      if (ohos::js::Property(env, share_mod, "SharePreviewMode", preview_enum) && preview_enum) {
        ohos::js::Property(env, preview_enum, "DETAIL", preview_mode);
      }
      if (!preview_mode) {
        preview_mode = ohos::js::Number(env, 1);
      }
      SetNamed(env, options, "previewMode", preview_mode);

      napi_value selection_mode = nullptr;
      napi_value selection_enum = nullptr;
      if (ohos::js::Property(env, share_mod, "SelectionMode", selection_enum) && selection_enum) {
        ohos::js::Property(env, selection_enum, "SINGLE", selection_mode);
      }
      if (!selection_mode) {
        selection_mode = ohos::js::Number(env, 0);
      }
      SetNamed(env, options, "selectionMode", selection_mode);

      if (anchor_rect.has_value()) {
        napi_value anchor = nullptr;
        napi_value offset = nullptr;
        napi_value size = nullptr;
        if (napi_create_object(env, &anchor) == napi_ok &&
            napi_create_object(env, &offset) == napi_ok &&
            napi_create_object(env, &size) == napi_ok) {
          SetNamed(env, offset, "x", ohos::js::Number(env, anchor_rect->x));
          SetNamed(env, offset, "y", ohos::js::Number(env, anchor_rect->y));
          SetNamed(env, size, "width", ohos::js::Number(env, anchor_rect->width));
          SetNamed(env, size, "height", ohos::js::Number(env, anchor_rect->height));
          SetNamed(env, anchor, "windowOffset", offset);
          SetNamed(env, anchor, "size", size);
          SetNamed(env, options, "anchor", anchor);
        }
      }
    }

    // Attach 'dismiss' listener before showing so panel close settles the callback.
    bool dismiss_attached = false;
    napi_value dismiss_fn = nullptr;
    auto* holder = new std::shared_ptr<OhosShareSession>(session);
    if (napi_create_function(env, "nativeapi.shareDismiss", NAPI_AUTO_LENGTH, OnShareDismiss,
                             holder, &dismiss_fn) == napi_ok &&
        dismiss_fn) {
      napi_add_finalizer(env, dismiss_fn, holder, FinalizeSessionHolder, nullptr, nullptr);
      napi_value event_name = ohos::js::CreateString(env, "dismiss");
      napi_value ignored = nullptr;
      if (event_name && ohos::js::Call(env, controller, "on", {event_name, dismiss_fn}, ignored)) {
        dismiss_attached = true;
      }
    } else {
      delete holder;
    }

    napi_value promise = nullptr;
    std::vector<napi_value> show_args;
    show_args.push_back(context);
    if (options) {
      show_args.push_back(options);
    }
    if (!ohos::js::Call(env, controller, "show", show_args, promise)) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "ShareController.show() invocation failed";
      session->Settle(std::move(failed));
      return;
    }

    if (ohos::js::IsPromise(env, promise)) {
      if (!ohos::AttachPromiseCallbacks(
              env, promise,
              [session, dismiss_attached](napi_env, napi_value) {
                if (!dismiss_attached) {
                  ShareResult done;
                  done.status = ShareStatus::Completed;
                  session->Settle(std::move(done));
                }
              },
              [session](napi_env cb_env, napi_value err) {
                int32_t code = 0;
                (void)ohos::js::ErrorCode(cb_env, err, code);
                const std::string msg = ohos::js::ErrorMessage(cb_env, err);
                NATIVEAPI_LOG_WARN("ShareManager",
                                   "ShareController.show rejected (" << code << "): " << msg);
                ShareResult failed;
                failed.status = ShareStatus::Failed;
                failed.error_message =
                    "ShareController.show failed (" + std::to_string(code) + "): " + msg;
                session->Settle(std::move(failed));
              },
              [session]() {
                ShareResult failed;
                failed.status = ShareStatus::Failed;
                failed.error_message = "Share UI environment or context was detached";
                session->Settle(std::move(failed), /*env_tearing_down=*/true);
              })) {
        ShareResult failed;
        failed.status = ShareStatus::Failed;
        failed.error_message = "Failed to attach Promise callbacks to ShareController.show()";
        session->Settle(std::move(failed));
      }
    } else if (!dismiss_attached) {
      ShareResult done;
      done.status = ShareStatus::Completed;
      session->Settle(std::move(done));
    }
  });

  if (!ran) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "OpenHarmony UIAbilityContext is not attached";
    session->Settle(std::move(failed));
  }
}

}  // namespace

bool PlatformIsSupported() { return true; }

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback) {
  auto content_copy = content;
  auto cb_shared =
      std::make_shared<std::function<void(const ShareResult&)>>(std::move(callback));

  if (!ohos::IsInitialized()) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "OpenHarmony runtime is not initialized";
    DeliverShareResult(std::move(*cb_shared), std::move(failed));
    return;
  }

  if (!ohos::Post([content_copy = std::move(content_copy), anchor_rect, cb_shared]() mutable {
        LaunchShareOnOhosUi(std::move(content_copy), anchor_rect, std::move(*cb_shared));
      })) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to dispatch share request onto OpenHarmony UI thread";
    DeliverShareResult(std::move(*cb_shared), std::move(failed));
  }
}

}  // namespace nativeapi::share_internal
