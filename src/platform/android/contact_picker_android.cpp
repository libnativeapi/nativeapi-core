#include <jni.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../contact_picker_impl.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

namespace {

using namespace nativeapi;

constexpr int kActivityResultOk = -1;
constexpr int kActivityResultCanceled = 0;
constexpr const char* kPhoneMimeType = "vnd.android.cursor.item/phone_v2";
constexpr const char* kEmailMimeType = "vnd.android.cursor.item/email_v2";

struct CursorCloseGuard {
  JNIEnv* env = nullptr;
  jobject cursor = nullptr;
  jmethodID close_method = nullptr;

  ~CursorCloseGuard() {
    if (env && cursor && close_method) {
      env->CallVoidMethod(cursor, close_method);
      android::ClearException(env);
    }
  }
};

std::string ReadCursorString(JNIEnv* env,
                             jobject cursor,
                             jmethodID get_column_index,
                             jmethodID is_null,
                             jmethodID get_string,
                             const char* column_name) {
  jstring col_str = android::ToJavaString(env, column_name);
  if (!col_str) {
    return {};
  }
  const jint idx = env->CallIntMethod(cursor, get_column_index, col_str);
  env->DeleteLocalRef(col_str);
  if (android::ClearException(env) || idx < 0) {
    return {};
  }
  const jboolean null_val = env->CallBooleanMethod(cursor, is_null, idx);
  if (android::ClearException(env) || null_val == JNI_TRUE) {
    return {};
  }
  jstring raw = static_cast<jstring>(env->CallObjectMethod(cursor, get_string, idx));
  if (android::ClearException(env) || !raw) {
    return {};
  }
  std::string result;
  try {
    result = android::FromJavaString(env, raw);
  } catch (...) {
    result.clear();
  }
  env->DeleteLocalRef(raw);
  return result;
}

jobjectArray MakeProjection(JNIEnv* env, const std::vector<std::string>& columns) {
  jclass string_cls = env->FindClass("java/lang/String");
  if (android::ClearException(env) || !string_cls) {
    return nullptr;
  }
  jobjectArray arr =
      env->NewObjectArray(static_cast<jsize>(columns.size()), string_cls, nullptr);
  env->DeleteLocalRef(string_cls);
  if (android::ClearException(env) || !arr) {
    return nullptr;
  }
  for (size_t i = 0; i < columns.size(); ++i) {
    jstring item = android::ToJavaString(env, columns[i]);
    if (!item) {
      env->DeleteLocalRef(arr);
      return nullptr;
    }
    env->SetObjectArrayElement(arr, static_cast<jsize>(i), item);
    env->DeleteLocalRef(item);
    if (android::ClearException(env)) {
      env->DeleteLocalRef(arr);
      return nullptr;
    }
  }
  return arr;
}

std::string UriToString(JNIEnv* env, jobject uri) {
  if (!env || !uri) {
    return {};
  }
  jclass uri_cls = env->GetObjectClass(uri);
  if (android::ClearException(env) || !uri_cls) {
    return {};
  }
  jmethodID to_string = env->GetMethodID(uri_cls, "toString", "()Ljava/lang/String;");
  env->DeleteLocalRef(uri_cls);
  if (android::ClearException(env) || !to_string) {
    return {};
  }
  jstring str = static_cast<jstring>(env->CallObjectMethod(uri, to_string));
  if (android::ClearException(env) || !str) {
    return {};
  }
  std::string out;
  try {
    out = android::FromJavaString(env, str);
  } catch (...) {
    out.clear();
  }
  env->DeleteLocalRef(str);
  return out;
}

// Best-effort query of a contact sub-URI (e.g. `<contactUri>/data` or
// `<contactUri>/entities`) for phone numbers and email addresses. Swallows
// SecurityException when the provider restricts sub-URI access without
// READ_CONTACTS, keeping zero-permission picking functional.
bool QuerySubUriData(JNIEnv* env,
                     jobject resolver,
                     jmethodID query_method,
                     jobject contact_uri,
                     const char* directory_segment,
                     std::vector<std::string>& phone_numbers,
                     std::vector<std::string>& emails) {
  if (env->PushLocalFrame(32) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool queried = false;
  jclass uri_cls = env->FindClass("android/net/Uri");
  jmethodID with_appended =
      uri_cls ? env->GetStaticMethodID(uri_cls, "withAppendedPath",
                                       "(Landroid/net/Uri;Ljava/lang/String;)Landroid/net/Uri;")
              : nullptr;
  jstring segment = with_appended ? android::ToJavaString(env, directory_segment) : nullptr;
  jobject sub_uri = (uri_cls && with_appended && segment)
                        ? env->CallStaticObjectMethod(uri_cls, with_appended, contact_uri, segment)
                        : nullptr;
  if (!android::ClearException(env) && sub_uri) {
    jobjectArray projection = MakeProjection(env, {"mimetype", "data1"});
    if (projection) {
      jobject cursor = env->CallObjectMethod(resolver, query_method, sub_uri, projection, nullptr,
                                             nullptr, nullptr);
      if (!android::ClearException(env) && cursor) {
        jclass cursor_cls = env->GetObjectClass(cursor);
        jmethodID move_to_next =
            cursor_cls ? env->GetMethodID(cursor_cls, "moveToNext", "()Z") : nullptr;
        jmethodID get_col =
            cursor_cls ? env->GetMethodID(cursor_cls, "getColumnIndex", "(Ljava/lang/String;)I")
                       : nullptr;
        jmethodID is_null = cursor_cls ? env->GetMethodID(cursor_cls, "isNull", "(I)Z") : nullptr;
        jmethodID get_str =
            cursor_cls ? env->GetMethodID(cursor_cls, "getString", "(I)Ljava/lang/String;")
                       : nullptr;
        jmethodID close_fn = cursor_cls ? env->GetMethodID(cursor_cls, "close", "()V") : nullptr;
        CursorCloseGuard guard{env, cursor, close_fn};
        if (!android::ClearException(env) && move_to_next && get_col && is_null && get_str) {
          queried = true;
          while (env->CallBooleanMethod(cursor, move_to_next) == JNI_TRUE) {
            if (android::ClearException(env)) {
              break;
            }
            const std::string mime =
                ReadCursorString(env, cursor, get_col, is_null, get_str, "mimetype");
            const std::string val =
                ReadCursorString(env, cursor, get_col, is_null, get_str, "data1");
            if (mime == kPhoneMimeType) {
              detail::AppendUniqueNonEmpty(phone_numbers, val);
            } else if (mime == kEmailMimeType) {
              detail::AppendUniqueNonEmpty(emails, val);
            }
          }
          android::ClearException(env);
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return queried;
}

std::shared_ptr<PickedContact> ReadContactFromUri(JNIEnv* env,
                                                  jobject resolver,
                                                  jmethodID query_method,
                                                  jobject contact_uri) {
  if (!env || !resolver || !query_method || !contact_uri) {
    return nullptr;
  }
  if (env->PushLocalFrame(32) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }

  std::string identifier;
  std::string display_name;
  std::vector<std::string> phone_numbers;
  std::vector<std::string> emails;
  bool found_row = false;

  jobject cursor = env->CallObjectMethod(resolver, query_method, contact_uri, nullptr, nullptr,
                                         nullptr, nullptr);
  if (!android::ClearException(env) && cursor) {
    jclass cursor_cls = env->GetObjectClass(cursor);
    jmethodID move_to_first =
        cursor_cls ? env->GetMethodID(cursor_cls, "moveToFirst", "()Z") : nullptr;
    jmethodID get_col =
        cursor_cls ? env->GetMethodID(cursor_cls, "getColumnIndex", "(Ljava/lang/String;)I")
                   : nullptr;
    jmethodID is_null = cursor_cls ? env->GetMethodID(cursor_cls, "isNull", "(I)Z") : nullptr;
    jmethodID get_str =
        cursor_cls ? env->GetMethodID(cursor_cls, "getString", "(I)Ljava/lang/String;") : nullptr;
    jmethodID close_fn = cursor_cls ? env->GetMethodID(cursor_cls, "close", "()V") : nullptr;
    CursorCloseGuard guard{env, cursor, close_fn};

    if (!android::ClearException(env) && move_to_first && get_col && is_null && get_str) {
      const jboolean has_row = env->CallBooleanMethod(cursor, move_to_first);
      if (!android::ClearException(env) && has_row == JNI_TRUE) {
        found_row = true;
        const std::string lookup =
            ReadCursorString(env, cursor, get_col, is_null, get_str, "lookup");
        const std::string id = ReadCursorString(env, cursor, get_col, is_null, get_str, "_id");
        identifier = !lookup.empty() ? lookup : (!id.empty() ? id : UriToString(env, contact_uri));

        display_name = ReadCursorString(env, cursor, get_col, is_null, get_str, "display_name");
        if (display_name.empty()) {
          display_name =
              ReadCursorString(env, cursor, get_col, is_null, get_str, "display_name_alt");
        }

        // If the picker returned a Data URI directly (e.g. Phone/Email row), extract data1.
        const std::string mime =
            ReadCursorString(env, cursor, get_col, is_null, get_str, "mimetype");
        const std::string data1 =
            ReadCursorString(env, cursor, get_col, is_null, get_str, "data1");
        if (!data1.empty()) {
          if (mime == kPhoneMimeType) {
            detail::AppendUniqueNonEmpty(phone_numbers, data1);
          } else if (mime == kEmailMimeType) {
            detail::AppendUniqueNonEmpty(emails, data1);
          }
        }
      }
    }
  }

  if (found_row) {
    // Best-effort sub-URI read for phones & emails under temporary URI grant.
    if (!QuerySubUriData(env, resolver, query_method, contact_uri, "data", phone_numbers, emails)) {
      QuerySubUriData(env, resolver, query_method, contact_uri, "entities", phone_numbers, emails);
    }
  }

  env->PopLocalFrame(nullptr);

  if (!found_row) {
    return nullptr;
  }
  return detail::ContactPickerAccess::MakeContact(std::move(identifier), std::move(display_name),
                                                  std::move(phone_numbers), std::move(emails));
}

jobject CreateContactPickIntent(JNIEnv* env, bool allow_multiple) {
  jclass intent_cls = env->FindClass("android/content/Intent");
  if (android::ClearException(env) || !intent_cls) {
    return nullptr;
  }

  jobject contacts_uri = nullptr;
  jclass contacts_cls = env->FindClass("android/provider/ContactsContract$Contacts");
  if (!android::ClearException(env) && contacts_cls) {
    jfieldID uri_field = env->GetStaticFieldID(contacts_cls, "CONTENT_URI", "Landroid/net/Uri;");
    if (!android::ClearException(env) && uri_field) {
      contacts_uri = env->GetStaticObjectField(contacts_cls, uri_field);
      android::ClearException(env);
    }
    env->DeleteLocalRef(contacts_cls);
  }
  if (!contacts_uri) {
    jclass uri_cls = env->FindClass("android/net/Uri");
    jmethodID parse =
        uri_cls ? env->GetStaticMethodID(uri_cls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;")
                : nullptr;
    jstring uri_str = parse ? android::ToJavaString(env, "content://com.android.contacts/contacts")
                            : nullptr;
    if (uri_cls && parse && uri_str) {
      contacts_uri = env->CallStaticObjectMethod(uri_cls, parse, uri_str);
      android::ClearException(env);
    }
    if (uri_str) {
      env->DeleteLocalRef(uri_str);
    }
    if (uri_cls) {
      env->DeleteLocalRef(uri_cls);
    }
  }
  if (!contacts_uri) {
    env->DeleteLocalRef(intent_cls);
    return nullptr;
  }

  jstring action = android::ToJavaString(env, "android.intent.action.PICK");
  jmethodID ctor =
      env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
  jobject intent =
      (action && ctor) ? env->NewObject(intent_cls, ctor, action, contacts_uri) : nullptr;
  if (action) {
    env->DeleteLocalRef(action);
  }
  env->DeleteLocalRef(contacts_uri);

  if (android::ClearException(env) || !intent) {
    env->DeleteLocalRef(intent_cls);
    return nullptr;
  }

  if (allow_multiple) {
    jmethodID put_extra = env->GetMethodID(intent_cls, "putExtra",
                                           "(Ljava/lang/String;Z)Landroid/content/Intent;");
    jstring key =
        put_extra ? android::ToJavaString(env, "android.intent.extra.ALLOW_MULTIPLE") : nullptr;
    if (put_extra && key) {
      jobject ignored = env->CallObjectMethod(intent, put_extra, key, JNI_TRUE);
      android::ClearException(env);
      if (ignored) {
        env->DeleteLocalRef(ignored);
      }
    }
    if (key) {
      env->DeleteLocalRef(key);
    }
  }

  env->DeleteLocalRef(intent_cls);
  return intent;
}

std::vector<std::shared_ptr<PickedContact>> ExtractContactsFromIntent(JNIEnv* env,
                                                                      jobject intent,
                                                                      bool allow_multiple) {
  std::vector<std::shared_ptr<PickedContact>> contacts;
  if (!env || !intent) {
    return contacts;
  }
  jobject app_context = android::ApplicationContext();
  if (!app_context) {
    return contacts;
  }
  if (env->PushLocalFrame(48) != JNI_OK) {
    android::ClearException(env);
    return contacts;
  }

  jclass context_cls = env->GetObjectClass(app_context);
  jmethodID get_resolver =
      context_cls
          ? env->GetMethodID(context_cls, "getContentResolver", "()Landroid/content/ContentResolver;")
          : nullptr;
  jobject resolver = (!android::ClearException(env) && get_resolver)
                         ? env->CallObjectMethod(app_context, get_resolver)
                         : nullptr;
  jclass resolver_cls = (!android::ClearException(env) && resolver)
                            ? env->GetObjectClass(resolver)
                            : nullptr;
  jmethodID query_method =
      resolver_cls
          ? env->GetMethodID(resolver_cls, "query",
                             "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;"
                             "[Ljava/lang/String;Ljava/lang/String;)Landroid/database/Cursor;")
          : nullptr;

  if (!android::ClearException(env) && resolver && query_method) {
    jclass intent_cls = env->GetObjectClass(intent);
    bool handled_clip = false;

    if (allow_multiple && intent_cls) {
      jmethodID get_clip =
          env->GetMethodID(intent_cls, "getClipData", "()Landroid/content/ClipData;");
      jobject clip_data =
          (!android::ClearException(env) && get_clip)
              ? env->CallObjectMethod(intent, get_clip)
              : nullptr;
      if (!android::ClearException(env) && clip_data) {
        jclass clip_cls = env->GetObjectClass(clip_data);
        jmethodID get_count = clip_cls ? env->GetMethodID(clip_cls, "getItemCount", "()I") : nullptr;
        jmethodID get_item =
            clip_cls
                ? env->GetMethodID(clip_cls, "getItemAt", "(I)Landroid/content/ClipData$Item;")
                : nullptr;
        if (!android::ClearException(env) && get_count && get_item) {
          const jint count = env->CallIntMethod(clip_data, get_count);
          if (!android::ClearException(env) && count > 0) {
            for (jint i = 0; i < count; ++i) {
              jobject item = env->CallObjectMethod(clip_data, get_item, i);
              if (android::ClearException(env) || !item) {
                continue;
              }
              jclass item_cls = env->GetObjectClass(item);
              jmethodID get_uri =
                  item_cls ? env->GetMethodID(item_cls, "getUri", "()Landroid/net/Uri;") : nullptr;
              jobject uri =
                  (!android::ClearException(env) && get_uri)
                      ? env->CallObjectMethod(item, get_uri)
                      : nullptr;
              if (!android::ClearException(env) && uri) {
                if (auto contact = ReadContactFromUri(env, resolver, query_method, uri)) {
                  contacts.push_back(std::move(contact));
                  handled_clip = true;
                }
                env->DeleteLocalRef(uri);
              }
              if (item_cls) {
                env->DeleteLocalRef(item_cls);
              }
              env->DeleteLocalRef(item);
            }
          }
        }
      }
    }

    if (!handled_clip && intent_cls) {
      jmethodID get_data = env->GetMethodID(intent_cls, "getData", "()Landroid/net/Uri;");
      jobject uri =
          (!android::ClearException(env) && get_data)
              ? env->CallObjectMethod(intent, get_data)
              : nullptr;
      if (!android::ClearException(env) && uri) {
        if (auto contact = ReadContactFromUri(env, resolver, query_method, uri)) {
          contacts.push_back(std::move(contact));
        }
      }
    }
  }

  env->PopLocalFrame(nullptr);
  return contacts;
}

}  // namespace

namespace nativeapi {

class ContactPicker::Impl {
 public:
  std::atomic<bool> in_flight{false};
};

ContactPicker::ContactPicker() : pimpl_(std::make_unique<Impl>()) {}

ContactPicker::~ContactPicker() = default;

bool ContactPicker::IsSupported() {
  return android::IsInitialized();
}

void ContactPicker::PickContacts(
    bool allow_multiple,
    std::function<void(std::shared_ptr<ContactPickSession>)> callback) {
  if (!callback) {
    return;
  }

  if (!android::IsInitialized()) {
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(ContactPickStatus::Failed,
                                                 "Android runtime is not initialized"));
    return;
  }

  auto* impl = pimpl_.get();
  if (impl->in_flight.exchange(true)) {
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(
            ContactPickStatus::Failed, "A contact picker session is already in progress"));
    return;
  }

  auto once = std::make_shared<std::atomic<bool>>(false);
  auto finish = [impl, once, callback = std::move(callback)](
                    ContactPickStatus status, std::string error_message,
                    std::vector<std::shared_ptr<PickedContact>> contacts) mutable {
    if (once->exchange(true)) {
      return;
    }
    impl->in_flight.store(false);
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(status, std::move(error_message),
                                                 std::move(contacts)));
  };

  if (!android::Post([allow_multiple, finish]() mutable {
        android::Environment scope;
        JNIEnv* env = scope.get();
        if (!env) {
          finish(ContactPickStatus::Failed, "Failed to attach Android JNI environment", {});
          return;
        }

        jobject intent = CreateContactPickIntent(env, allow_multiple);
        if (!intent) {
          finish(ContactPickStatus::Failed, "Failed to construct Android contact picker Intent",
                 {});
          return;
        }

        const int request_code = android::AllocateActivityResultRequest(
            [allow_multiple, finish](JNIEnv* result_env, int result_code, jobject data) mutable {
              if (result_code == kActivityResultCanceled || !data) {
                finish(ContactPickStatus::Cancelled, {}, {});
                return;
              }
              if (result_code != kActivityResultOk) {
                finish(ContactPickStatus::Failed,
                       "Contact picker failed with Android result code " +
                           std::to_string(result_code),
                       {});
                return;
              }
              auto contacts = ExtractContactsFromIntent(result_env, data, allow_multiple);
              if (contacts.empty()) {
                finish(ContactPickStatus::Failed,
                       "Failed to read selected contact from returned content URI", {});
                return;
              }
              finish(ContactPickStatus::Ok, {}, std::move(contacts));
            });

        if (request_code < 0) {
          env->DeleteLocalRef(intent);
          finish(ContactPickStatus::Failed, "Failed to allocate Android activity result request",
                 {});
          return;
        }

        const bool started = android::StartActivityForResult(env, intent, request_code);
        env->DeleteLocalRef(intent);
        if (!started) {
          android::CancelActivityResultRequest(request_code);
          finish(ContactPickStatus::Failed,
                 "Failed to launch Android system contact picker activity", {});
        }
      })) {
    finish(ContactPickStatus::Failed, "Failed to post contact picker request to Android UI thread",
           {});
  }
}

}  // namespace nativeapi
