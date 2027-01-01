#include "../../nfc_impl.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

bool IsFunction(napi_env env, napi_value value) {
  if (!env || !value)
    return false;
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, value, &type) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return type == napi_function;
}

bool IsObject(napi_env env, napi_value value) {
  if (!env || !value)
    return false;
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, value, &type) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return type == napi_object;
}

std::vector<uint8_t> ReadNumberArray(napi_env env, napi_value array) {
  std::vector<uint8_t> out;
  if (!env || !array)
    return out;
  bool is_array = false;
  if (napi_is_array(env, array, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return out;
  }
  uint32_t length = 0;
  if (napi_get_array_length(env, array, &length) != napi_ok) {
    ohos::js::ClearException(env);
    return out;
  }
  out.reserve(length);
  for (uint32_t i = 0; i < length; ++i) {
    napi_value elem = nullptr;
    int32_t byte_val = 0;
    if (napi_get_element(env, array, i, &elem) != napi_ok ||
        napi_get_value_int32(env, elem, &byte_val) != napi_ok) {
      ohos::js::ClearException(env);
      continue;
    }
    out.push_back(static_cast<uint8_t>(byte_val & 0xFF));
  }
  return out;
}

napi_value CreateNumberArray(napi_env env, const std::vector<uint8_t>& bytes) {
  napi_value arr = nullptr;
  if (napi_create_array_with_length(env, bytes.size(), &arr) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  for (size_t i = 0; i < bytes.size(); ++i) {
    napi_value num = nullptr;
    if (napi_create_uint32(env, bytes[i], &num) != napi_ok ||
        napi_set_element(env, arr, static_cast<uint32_t>(i), num) != napi_ok) {
      ohos::js::ClearException(env);
      return nullptr;
    }
  }
  return arr;
}

napi_value BuildElementName(napi_env env, napi_value context) {
  napi_value ability_info = nullptr;
  if (!ohos::js::Property(env, context, "abilityInfo", ability_info) ||
      !IsObject(env, ability_info)) {
    return nullptr;
  }
  const std::string bundle_name = ohos::js::StringProperty(env, ability_info, "bundleName");
  const std::string ability_name = ohos::js::StringProperty(env, ability_info, "name");
  const std::string module_name = ohos::js::StringProperty(env, ability_info, "moduleName");
  if (bundle_name.empty() || ability_name.empty())
    return nullptr;

  napi_value element = nullptr;
  if (napi_create_object(env, &element) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  napi_set_named_property(env, element, "bundleName", ohos::js::CreateString(env, bundle_name));
  napi_set_named_property(env, element, "abilityName", ohos::js::CreateString(env, ability_name));
  if (!module_name.empty()) {
    napi_set_named_property(env, element, "moduleName", ohos::js::CreateString(env, module_name));
  }
  ohos::js::ClearException(env);
  return element;
}

napi_value BuildDiscoveryTechnologies(napi_env env, napi_value tag_module) {
  const char* const kNames[] = {"NFC_A", "NFC_B", "NFC_F", "NFC_V", "NDEF", "NDEF_FORMATABLE"};
  const int32_t kFallbacks[] = {1, 2, 4, 5, 6, 7};
  napi_value arr = nullptr;
  if (napi_create_array(env, &arr) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  uint32_t idx = 0;
  for (size_t i = 0; i < 6; ++i) {
    int32_t tech = kFallbacks[i];
    ohos::js::Int32Property(env, tag_module, kNames[i], tech);
    napi_value val = nullptr;
    if (napi_create_int32(env, tech, &val) == napi_ok) {
      napi_set_element(env, arr, idx++, val);
    }
  }
  ohos::js::ClearException(env);
  return arr;
}

struct OhosNdefTagRef {
  std::mutex mutex;
  uint64_t generation = 0;
  napi_env env = nullptr;
  napi_ref ref = nullptr;
  uint64_t cleanup_token = 0;

  OhosNdefTagRef(uint64_t gen, napi_env e, napi_value ndef_tag_obj) : generation(gen), env(e) {
    if (env && ndef_tag_obj) {
      if (napi_create_reference(env, ndef_tag_obj, 1, &ref) != napi_ok) {
        ohos::js::ClearException(env);
        ref = nullptr;
      }
    }
  }

  void ReleaseOnUiThread() {
    napi_env local_env = nullptr;
    napi_ref local_ref = nullptr;
    uint64_t local_cleanup = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      local_env = env;
      local_ref = ref;
      local_cleanup = cleanup_token;
      env = nullptr;
      ref = nullptr;
      cleanup_token = 0;
    }
    if (local_cleanup != 0) {
      ohos::RemoveEnvironmentCleanup(local_cleanup);
    }
    if (local_env && local_ref) {
      napi_delete_reference(local_env, local_ref);
      ohos::js::ClearException(local_env);
    }
  }

  ~OhosNdefTagRef() {
    napi_ref pending = nullptr;
    uint64_t gen = 0;
    uint64_t local_cleanup = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      pending = ref;
      gen = generation;
      local_cleanup = cleanup_token;
      ref = nullptr;
      cleanup_token = 0;
    }
    if (local_cleanup != 0) {
      ohos::RemoveEnvironmentCleanup(local_cleanup);
    }
    if (pending && gen == ohos::EnvironmentGeneration()) {
      ohos::Post([pending, gen]() {
        if (gen != ohos::EnvironmentGeneration())
          return;
        ohos::WithEnvironment([pending](napi_env ui_env) {
          napi_delete_reference(ui_env, pending);
          ohos::js::ClearException(ui_env);
        });
      });
    }
  }
};

struct OhosNfcSession : std::enable_shared_from_this<OhosNfcSession> {
  std::mutex mutex;
  std::atomic<bool> active{false};
  std::atomic<bool> stop_emitted{false};
  std::atomic<int> writes_in_flight{0};
  bool invalidate_after_first_read = true;
  bool used_reader_mode_event = false;
  uint64_t generation = 0;
  uint64_t want_token = 0;
  uint64_t cleanup_token = 0;
  napi_ref element_name_ref = nullptr;
  napi_ref callback_ref = nullptr;
  std::string alert_message;
  NfcManager* manager = nullptr;
};

void StopOhosSession(const std::shared_ptr<OhosNfcSession>& session,
                     NfcSessionStopReason reason,
                     std::string message,
                     bool env_tearing_down);

std::vector<NfcNdefRecord> ReadOhosNdefRecords(napi_env env, napi_value ndef_tag) {
  std::vector<NfcNdefRecord> out;
  if (!env || !ndef_tag)
    return out;

  napi_value ndef_msg = nullptr;
  if (!ohos::js::Call(env, ndef_tag, "getNdefMessage", {}, ndef_msg) ||
      !IsObject(env, ndef_msg)) {
    return out;
  }

  napi_value rec_array = nullptr;
  if (!ohos::js::Call(env, ndef_msg, "getNdefRecords", {}, rec_array)) {
    return out;
  }

  bool is_array = false;
  if (napi_is_array(env, rec_array, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return out;
  }

  uint32_t count = 0;
  if (napi_get_array_length(env, rec_array, &count) != napi_ok) {
    ohos::js::ClearException(env);
    return out;
  }

  for (uint32_t i = 0; i < count; ++i) {
    napi_value rec_obj = nullptr;
    if (napi_get_element(env, rec_array, i, &rec_obj) != napi_ok || !IsObject(env, rec_obj)) {
      ohos::js::ClearException(env);
      continue;
    }

    int32_t tnf_val = 0;
    ohos::js::Int32Property(env, rec_obj, "tnf", tnf_val);

    napi_value type_val = nullptr;
    napi_value id_val = nullptr;
    napi_value payload_val = nullptr;
    ohos::js::Property(env, rec_obj, "rtdType", type_val);
    ohos::js::Property(env, rec_obj, "id", id_val);
    ohos::js::Property(env, rec_obj, "payload", payload_val);

    out.push_back(nfc_internal::MakeNdefRecord(
        nfc_internal::TnfFromByte(static_cast<uint8_t>(tnf_val)),
        ReadNumberArray(env, type_val), ReadNumberArray(env, id_val),
        ReadNumberArray(env, payload_val)));
  }
  return out;
}

void HandleOhosTagInfo(napi_env env,
                       const std::shared_ptr<OhosNfcSession>& session,
                       napi_value tag_info) {
  if (!env || !session || !session->active.load(std::memory_order_acquire) ||
      !IsObject(env, tag_info)) {
    return;
  }

  napi_value uid_prop = nullptr;
  std::string uid_hex;
  if (ohos::js::Property(env, tag_info, "uid", uid_prop)) {
    uid_hex = nfc_internal::BytesToUpperHex(ReadNumberArray(env, uid_prop));
  }

  napi_value tag_module = nullptr;
  if (!ohos::js::Module(env, "@ohos.nfc.tag", tag_module) || !IsObject(env, tag_module)) {
    return;
  }

  napi_value ndef_tag = nullptr;
  if (!ohos::js::Call(env, tag_module, "getNdef", {tag_info}, ndef_tag) ||
      !IsObject(env, ndef_tag)) {
    // Fallback name used in some OpenHarmony API versions.
    if (!ohos::js::Call(env, tag_module, "getNdefTag", {tag_info}, ndef_tag) ||
        !IsObject(env, ndef_tag)) {
      return;
    }
  }

  bool writable = false;
  napi_value writable_val = nullptr;
  if (ohos::js::Call(env, ndef_tag, "isNdefWritable", {}, writable_val)) {
    napi_get_value_bool(env, writable_val, &writable);
    ohos::js::ClearException(env);
  }

  int max_capacity = 0;
  napi_value max_size_val = nullptr;
  if (ohos::js::Call(env, ndef_tag, "getMaxTransmitSize", {}, max_size_val)) {
    int32_t raw_size = 0;
    if (napi_get_value_int32(env, max_size_val, &raw_size) == napi_ok && raw_size > 0) {
      max_capacity = static_cast<int>(raw_size);
    }
    ohos::js::ClearException(env);
  }

  auto records = ReadOhosNdefRecords(env, ndef_tag);

  const uint64_t generation = ohos::EnvironmentGeneration();
  auto ndef_ref = std::make_shared<OhosNdefTagRef>(generation, env, ndef_tag);
  if (ndef_ref->ref) {
    std::weak_ptr<OhosNdefTagRef> weak_ref = ndef_ref;
    ndef_ref->cleanup_token = ohos::AddEnvironmentCleanup(generation, [weak_ref]() {
      if (auto locked = weak_ref.lock()) {
        locked->ReleaseOnUiThread();
      }
    });
  }

  auto writer = [session, ndef_ref, generation](const std::vector<NfcNdefRecord>& to_write,
                                                std::function<void(bool)> callback) {
    std::vector<nfc_internal::RawNdefRecord> raw_records;
    std::vector<uint8_t> encoded_msg;
    if (!nfc_internal::ResolveRecordsBytes(to_write, raw_records) ||
        !nfc_internal::EncodeNdefMessage(raw_records, encoded_msg)) {
      nfc_internal::DeliverWriteCallback(std::move(callback), false);
      return;
    }

    session->writes_in_flight.fetch_add(1, std::memory_order_acq_rel);
    auto shared_cb = std::make_shared<std::function<void(bool)>>(std::move(callback));
    auto settled = std::make_shared<std::atomic<bool>>(false);
    auto finish_write = [session, shared_cb, settled](bool ok) {
      if (settled->exchange(true, std::memory_order_acq_rel))
        return;
      const int remaining =
          session->writes_in_flight.fetch_sub(1, std::memory_order_acq_rel) - 1;
      nfc_internal::DeliverWriteCallback(
          [shared_cb](bool result) {
            if (shared_cb && *shared_cb) {
              (*shared_cb)(result);
            }
          },
          ok);
      if (session->invalidate_after_first_read && remaining <= 0 &&
          session->active.load(std::memory_order_acquire)) {
        ohos::Post([session]() {
          if (session->active.load(std::memory_order_acquire)) {
            StopOhosSession(session, NfcSessionStopReason::Completed, "", false);
          }
        });
      }
    };

    const bool posted = ohos::Post([ndef_ref, generation, encoded_msg = std::move(encoded_msg),
                                    finish_write]() {
      if (generation != ohos::EnvironmentGeneration()) {
        finish_write(false);
        return;
      }
      bool attached = false;
      ohos::WithEnvironment([&](napi_env ui_env) {
        napi_ref target_ref = nullptr;
        {
          std::lock_guard<std::mutex> lock(ndef_ref->mutex);
          target_ref = ndef_ref->ref;
        }
        if (!target_ref)
          return;

        napi_value ndef_obj = nullptr;
        if (napi_get_reference_value(ui_env, target_ref, &ndef_obj) != napi_ok ||
            !IsObject(ui_env, ndef_obj)) {
          ohos::js::ClearException(ui_env);
          return;
        }

        napi_value tag_mod = nullptr;
        if (!ohos::js::Module(ui_env, "@ohos.nfc.tag", tag_mod) || !IsObject(ui_env, tag_mod)) {
          return;
        }

        napi_value raw_bytes_js = CreateNumberArray(ui_env, encoded_msg);
        if (!raw_bytes_js)
          return;

        napi_value ndef_message = nullptr;
        napi_value ndef_ns = nullptr;
        if (ohos::js::Property(ui_env, tag_mod, "ndef", ndef_ns) && IsObject(ui_env, ndef_ns)) {
          ohos::js::Call(ui_env, ndef_ns, "createNdefMessage", {raw_bytes_js}, ndef_message);
        }
        if (!IsObject(ui_env, ndef_message)) {
          ohos::js::Call(ui_env, ndef_obj, "createNdefMessage", {raw_bytes_js}, ndef_message);
        }
        if (!IsObject(ui_env, ndef_message))
          return;

        // Best-effort connect before writing (some tags are already connected).
        napi_value ignored = nullptr;
        if (!ohos::js::Call(ui_env, ndef_obj, "connect", {}, ignored)) {
          ohos::js::Call(ui_env, ndef_obj, "connectTag", {}, ignored);
        }

        napi_value write_result = nullptr;
        if (!ohos::js::Call(ui_env, ndef_obj, "writeNdef", {ndef_message}, write_result)) {
          return;
        }

        if (ohos::js::IsPromise(ui_env, write_result)) {
          attached = ohos::AttachPromiseCallbacks(
              ui_env, write_result,
              [finish_write](napi_env, napi_value) { finish_write(true); },
              [finish_write](napi_env err_env, napi_value err) {
                NATIVEAPI_LOG_WARN("NFC", "OHOS writeNdef rejected: "
                                              << ohos::js::ErrorMessage(err_env, err));
                finish_write(false);
              },
              [finish_write]() { finish_write(false); });
        } else {
          attached = true;
          finish_write(true);
        }
      });
      if (!attached) {
        finish_write(false);
      }
    });
    if (!posted) {
      finish_write(false);
    }
  };

  auto tag = nfc_internal::Access::CreateTag(uid_hex, writable, max_capacity,
                                             std::move(records), std::move(writer));

  if (session->manager) {
    nfc_internal::Access::EmitTagDiscoveredSync(session->manager, std::move(tag));
  }
  if (session->invalidate_after_first_read &&
      session->writes_in_flight.load(std::memory_order_acquire) == 0 &&
      session->active.load(std::memory_order_acquire)) {
    StopOhosSession(session, NfcSessionStopReason::Completed, "", false);
  }
}

napi_value OnForegroundTagCallback(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);

  if (data) {
    auto session = *static_cast<std::shared_ptr<OhosNfcSession>*>(data);
    // registerForegroundDispatch passes (tagInfo), whereas tag.on('readerMode')
    // passes (err, tagInfo). Support both cleanly.
    napi_value tag_info = nullptr;
    if (argc >= 2 && IsObject(env, argv[1])) {
      tag_info = argv[1];
    } else if (argc >= 1 && IsObject(env, argv[0])) {
      tag_info = argv[0];
    }
    if (tag_info) {
      HandleOhosTagInfo(env, session, tag_info);
    }
  }

  napi_value undef = nullptr;
  napi_get_undefined(env, &undef);
  return undef;
}

void StopOhosSession(const std::shared_ptr<OhosNfcSession>& session,
                     NfcSessionStopReason reason,
                     std::string message,
                     bool env_tearing_down) {
  if (!session)
    return;
  session->active.store(false, std::memory_order_release);

  uint64_t want_token = 0;
  uint64_t cleanup_token = 0;
  uint64_t generation = 0;
  bool used_reader_mode_event = false;
  napi_ref element_ref = nullptr;
  napi_ref cb_ref = nullptr;
  NfcManager* mgr = nullptr;
  {
    std::lock_guard<std::mutex> lock(session->mutex);
    want_token = session->want_token;
    session->want_token = 0;
    cleanup_token = session->cleanup_token;
    session->cleanup_token = 0;
    generation = session->generation;
    used_reader_mode_event = session->used_reader_mode_event;
    element_ref = session->element_name_ref;
    session->element_name_ref = nullptr;
    cb_ref = session->callback_ref;
    session->callback_ref = nullptr;
    mgr = session->manager;
  }

  if (want_token != 0) {
    ohos::UnregisterWantHandler(want_token);
  }
  if (!env_tearing_down && cleanup_token != 0) {
    ohos::RemoveEnvironmentCleanup(cleanup_token);
  }

  if (!env_tearing_down && generation == ohos::EnvironmentGeneration()) {
    ohos::WithEnvironment([element_ref, cb_ref, used_reader_mode_event](napi_env env) {
      napi_value tag_module = nullptr;
      napi_value element_name = nullptr;
      if (element_ref &&
          napi_get_reference_value(env, element_ref, &element_name) == napi_ok &&
          IsObject(env, element_name) &&
          ohos::js::Module(env, "@ohos.nfc.tag", tag_module) && IsObject(env, tag_module)) {
        napi_value ignored = nullptr;
        if (used_reader_mode_event) {
          ohos::js::Call(env, tag_module, "off",
                         {ohos::js::CreateString(env, "readerMode"), element_name}, ignored);
        } else {
          ohos::js::Call(env, tag_module, "unregisterForegroundDispatch", {element_name}, ignored);
        }
      }
      if (element_ref) {
        napi_delete_reference(env, element_ref);
      }
      if (cb_ref) {
        napi_delete_reference(env, cb_ref);
      }
      ohos::js::ClearException(env);
    });
  }

  if (!session->stop_emitted.exchange(true, std::memory_order_acq_rel) && mgr &&
      !env_tearing_down) {
    nfc_internal::Access::EmitSessionStoppedAsync(mgr, reason, std::move(message));
  }
}

}  // namespace

struct NfcManager::Impl::Platform {
  std::mutex mutex;
  std::shared_ptr<OhosNfcSession> current_session;
};

bool NfcManager::IsSupported() {
  if (!ohos::IsInitialized())
    return false;
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value controller = nullptr;
    napi_value tag = nullptr;
    napi_value fn_open = nullptr;
    napi_value fn_state = nullptr;
    napi_value fn_ndef = nullptr;
    if (ohos::js::Module(env, "@ohos.nfc.controller", controller) && IsObject(env, controller) &&
        ohos::js::Module(env, "@ohos.nfc.tag", tag) && IsObject(env, tag)) {
      const bool has_ctrl = (ohos::js::Property(env, controller, "isNfcOpen", fn_open) &&
                             IsFunction(env, fn_open)) ||
                            (ohos::js::Property(env, controller, "getNfcState", fn_state) &&
                             IsFunction(env, fn_state));
      const bool has_tag = (ohos::js::Property(env, tag, "getNdef", fn_ndef) &&
                            IsFunction(env, fn_ndef)) ||
                           (ohos::js::Property(env, tag, "getNdefTag", fn_ndef) &&
                            IsFunction(env, fn_ndef));
      supported = has_ctrl && has_tag;
    }
  });
  return supported;
}

bool NfcManager::IsNdefWriteSupported() {
  return IsSupported();
}

NfcManager::Impl::Impl(NfcManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

NfcManager::Impl::~Impl() {
  StopTagSession();
}

bool NfcManager::Impl::IsEnabled() const {
  if (!ohos::IsInitialized())
    return false;
  bool enabled = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value controller = nullptr;
    if (!ohos::js::Module(env, "@ohos.nfc.controller", controller) || !IsObject(env, controller)) {
      return;
    }
    napi_value open_val = nullptr;
    if (ohos::js::Call(env, controller, "isNfcOpen", {}, open_val)) {
      if (napi_get_value_bool(env, open_val, &enabled) == napi_ok) {
        return;
      }
      ohos::js::ClearException(env);
    }
    napi_value state_val = nullptr;
    if (ohos::js::Call(env, controller, "getNfcState", {}, state_val)) {
      int32_t state = 0;
      if (napi_get_value_int32(env, state_val, &state) == napi_ok) {
        // NfcState.STATE_ON == 3 in @ohos.nfc.controller
        enabled = (state == 3);
      }
      ohos::js::ClearException(env);
    }
  });
  return enabled;
}

bool NfcManager::Impl::StartTagSession(const std::string& alert_message,
                                       bool invalidate_after_first_read) {
  if (!IsEnabled())
    return false;

  std::shared_ptr<OhosNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->current_session &&
        platform->current_session->active.load(std::memory_order_acquire)) {
      return false;
    }
    session = std::make_shared<OhosNfcSession>();
    session->active.store(true, std::memory_order_release);
    session->invalidate_after_first_read = invalidate_after_first_read;
    session->alert_message = alert_message;
    session->manager = owner;
    session->generation = ohos::EnvironmentGeneration();
    platform->current_session = session;
  }

  bool started = false;
  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value tag_module = nullptr;
    if (!ohos::js::Module(env, "@ohos.nfc.tag", tag_module) || !IsObject(env, tag_module)) {
      return;
    }
    napi_value element_name = BuildElementName(env, context);
    napi_value disc_tech = BuildDiscoveryTechnologies(env, tag_module);
    if (!element_name || !disc_tech)
      return;

    auto* holder = new std::shared_ptr<OhosNfcSession>(session);
    napi_value js_cb = nullptr;
    if (napi_create_function(env, "nativeapi.nfcForeground", NAPI_AUTO_LENGTH,
                             OnForegroundTagCallback, holder, &js_cb) != napi_ok) {
      delete holder;
      ohos::js::ClearException(env);
      return;
    }
    if (napi_add_finalizer(
            env, js_cb, holder,
            [](napi_env, void* p, void*) {
              delete static_cast<std::shared_ptr<OhosNfcSession>*>(p);
            },
            nullptr, nullptr) != napi_ok) {
      delete holder;
      ohos::js::ClearException(env);
      return;
    }

    napi_value ignored = nullptr;
    bool registered = false;
    bool used_reader_mode_event = false;
    if (ohos::js::Call(env, tag_module, "registerForegroundDispatch",
                       {element_name, disc_tech, js_cb}, ignored)) {
      registered = true;
    } else if (ohos::js::Call(env, tag_module, "on",
                              {ohos::js::CreateString(env, "readerMode"), element_name,
                               disc_tech, js_cb},
                              ignored)) {
      registered = true;
      used_reader_mode_event = true;
    }

    if (!registered)
      return;

    napi_ref elem_ref = nullptr;
    napi_ref cb_ref = nullptr;
    napi_create_reference(env, element_name, 1, &elem_ref);
    napi_create_reference(env, js_cb, 1, &cb_ref);
    ohos::js::ClearException(env);

    {
      std::lock_guard<std::mutex> lock(session->mutex);
      session->used_reader_mode_event = used_reader_mode_event;
      session->element_name_ref = elem_ref;
      session->callback_ref = cb_ref;
    }
    started = true;
  });

  if (!started) {
    session->active.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->current_session == session) {
      platform->current_session.reset();
    }
    return false;
  }

  const uint64_t want_token =
      ohos::RegisterWantHandler([session](napi_env env, napi_value want, bool) -> bool {
        if (!session->active.load(std::memory_order_acquire) || !env || !want)
          return false;
        napi_value tag_module = nullptr;
        napi_value tag_info = nullptr;
        if (!ohos::js::Module(env, "@ohos.nfc.tag", tag_module) || !IsObject(env, tag_module))
          return false;
        if (!ohos::js::Call(env, tag_module, "getTagInfo", {want}, tag_info) ||
            !IsObject(env, tag_info)) {
          return false;
        }
        HandleOhosTagInfo(env, session, tag_info);
        return true;
      });

  std::weak_ptr<OhosNfcSession> weak_session = session;
  const uint64_t cleanup_token =
      ohos::AddEnvironmentCleanup(session->generation, [weak_session]() {
        if (auto locked = weak_session.lock()) {
          StopOhosSession(locked, NfcSessionStopReason::SystemError,
                          "OpenHarmony UI environment destroyed", true);
        }
      });

  bool unregister_immediately = false;
  {
    std::lock_guard<std::mutex> lock(session->mutex);
    if (session->active.load(std::memory_order_acquire)) {
      session->want_token = want_token;
      session->cleanup_token = cleanup_token;
    } else {
      unregister_immediately = true;
    }
  }
  if (unregister_immediately) {
    if (want_token != 0) {
      ohos::UnregisterWantHandler(want_token);
    }
    if (cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(cleanup_token);
    }
  }
  return true;
}

void NfcManager::Impl::SetSessionAlertMessage(const std::string& alert_message) {
  std::shared_ptr<OhosNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    session = platform->current_session;
  }
  if (!session)
    return;
  std::lock_guard<std::mutex> lock(session->mutex);
  session->alert_message = alert_message;
}

void NfcManager::Impl::StopTagSession() {
  std::shared_ptr<OhosNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    session = std::move(platform->current_session);
  }
  if (!session || !session->active.load(std::memory_order_acquire))
    return;
  StopOhosSession(session, NfcSessionStopReason::Completed, "", false);
}

bool NfcManager::Impl::IsSessionActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->current_session &&
         platform->current_session->active.load(std::memory_order_acquire);
}

}  // namespace nativeapi
