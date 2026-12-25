#import <CoreNFC/CoreNFC.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../nfc_impl.h"

asm(".linker_option \"-weak_framework\", \"CoreNFC\"");

namespace nativeapi {
namespace {

template <typename T>
class ObjcRef {
 public:
  ObjcRef() = default;
  explicit ObjcRef(T value) : value_(value) {
#if !__has_feature(objc_arc)
    [value_ retain];
#endif
  }
  ObjcRef(const ObjcRef& other) : value_(other.value_) {
#if !__has_feature(objc_arc)
    [value_ retain];
#endif
  }
  ObjcRef& operator=(const ObjcRef& other) {
    if (this != &other) {
#if !__has_feature(objc_arc)
      [other.value_ retain];
      [value_ release];
#endif
      value_ = other.value_;
    }
    return *this;
  }
  ObjcRef(ObjcRef&& other) noexcept : value_(other.value_) {
    other.value_ = nil;
  }
  ObjcRef& operator=(ObjcRef&& other) noexcept {
    if (this != &other) {
#if !__has_feature(objc_arc)
      [value_ release];
#endif
      value_ = other.value_;
      other.value_ = nil;
    }
    return *this;
  }
  ~ObjcRef() {
#if !__has_feature(objc_arc)
    [value_ release];
#endif
  }

  T get() const { return value_; }

  void reset(T next = nil) {
#if !__has_feature(objc_arc)
    [next retain];
    [value_ release];
#endif
    value_ = next;
  }

 private:
  T value_ = nil;
};

template <typename T>
T AutoreleaseObj(T value) {
#if !__has_feature(objc_arc)
  return [value autorelease];
#else
  return value;
#endif
}

NSString* ToNSString(const std::string& value) {
  NSString* str = [[NSString alloc] initWithBytes:value.data()
                                           length:value.size()
                                         encoding:NSUTF8StringEncoding];
  return str ? AutoreleaseObj(str) : @"";
}

std::string FromNSString(NSString* value) {
  if (!value)
    return {};
  const char* utf8 = [value UTF8String];
  if (!utf8)
    return {};
  return std::string(utf8, [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
}

std::vector<uint8_t> FromNSData(NSData* data) {
  if (!data || data.length == 0 || !data.bytes)
    return {};
  const auto* ptr = static_cast<const uint8_t*>(data.bytes);
  return std::vector<uint8_t>(ptr, ptr + data.length);
}

NSData* ToNSData(const std::vector<uint8_t>& bytes) {
  if (bytes.empty())
    return [NSData data];
  return [NSData dataWithBytes:bytes.data() length:bytes.size()];
}

API_AVAILABLE(ios(13.0))
NfcTnfType FromCoreNfcTnf(NFCTypeNameFormat tnf) {
  switch (tnf) {
    case NFCTypeNameFormatEmpty:
      return NfcTnfType::Empty;
    case NFCTypeNameFormatNFCWellKnown:
      return NfcTnfType::WellKnown;
    case NFCTypeNameFormatMedia:
      return NfcTnfType::MimeMedia;
    case NFCTypeNameFormatAbsoluteURI:
      return NfcTnfType::AbsoluteUri;
    case NFCTypeNameFormatNFCExternal:
      return NfcTnfType::External;
    case NFCTypeNameFormatUnknown:
      return NfcTnfType::Unknown;
    case NFCTypeNameFormatUnchanged:
      return NfcTnfType::Unchanged;
    default:
      return NfcTnfType::Unknown;
  }
}

API_AVAILABLE(ios(13.0))
NFCTypeNameFormat ToCoreNfcTnf(NfcTnfType tnf) {
  switch (tnf) {
    case NfcTnfType::Empty:
      return NFCTypeNameFormatEmpty;
    case NfcTnfType::WellKnown:
      return NFCTypeNameFormatNFCWellKnown;
    case NfcTnfType::MimeMedia:
      return NFCTypeNameFormatMedia;
    case NfcTnfType::AbsoluteUri:
      return NFCTypeNameFormatAbsoluteURI;
    case NfcTnfType::External:
      return NFCTypeNameFormatNFCExternal;
    case NfcTnfType::Unknown:
      return NFCTypeNameFormatUnknown;
    case NfcTnfType::Unchanged:
      return NFCTypeNameFormatUnchanged;
  }
  return NFCTypeNameFormatUnknown;
}

API_AVAILABLE(ios(13.0))
std::vector<NfcNdefRecord> ConvertMessage(NFCNDEFMessage* message) {
  std::vector<NfcNdefRecord> records;
  if (!message)
    return records;
  for (NFCNDEFPayload* payload in message.records) {
    records.push_back(nfc_internal::MakeNdefRecord(
        FromCoreNfcTnf(payload.typeNameFormat), FromNSData(payload.type),
        FromNSData(payload.identifier), FromNSData(payload.payload)));
  }
  return records;
}

API_AVAILABLE(ios(13.0))
std::string ExtractTagUidHex(id<NFCNDEFTag> tag) {
  if (!tag)
    return {};
  id obj = static_cast<id>(tag);
  if ([obj respondsToSelector:@selector(identifier)]) {
    id identifier = [obj performSelector:@selector(identifier)];
    if ([identifier isKindOfClass:[NSData class]]) {
      NSData* data = static_cast<NSData*>(identifier);
      return nfc_internal::BytesToUpperHex(
          static_cast<const uint8_t*>(data.bytes), data.length);
    }
  }
  return {};
}

API_AVAILABLE(ios(13.0))
NfcSessionStopReason MapInvalidationError(NSError* error) {
  if (!error)
    return NfcSessionStopReason::Completed;
  if ([error.domain isEqualToString:NFCErrorDomain]) {
    switch (error.code) {
      case NFCReaderSessionInvalidationErrorUserCanceled:
        return NfcSessionStopReason::UserCancelled;
      case NFCReaderSessionInvalidationErrorSessionTimeout:
        return NfcSessionStopReason::Timeout;
      case NFCReaderSessionInvalidationErrorFirstNDEFTagRead:
        return NfcSessionStopReason::Completed;
      case NFCReaderErrorUnsupportedFeature:
        return NfcSessionStopReason::Unsupported;
      default:
        return NfcSessionStopReason::SystemError;
    }
  }
  return NfcSessionStopReason::SystemError;
}

bool IsCoreNfcRuntimeAvailable() {
  if (@available(iOS 13.0, *)) {
    Class session_cls = NSClassFromString(@"NFCNDEFReaderSession");
    if (!session_cls)
      return false;
    return [NFCNDEFReaderSession readingAvailable] == YES;
  }
  return false;
}

struct IosSessionState {
  std::mutex mutex;
  std::atomic<bool> active{false};
  std::atomic<bool> stop_emitted{false};
  std::atomic<int> writes_in_flight{0};
  bool invalidate_after_first_read = true;
  NfcManager* manager = nullptr;
  ObjcRef<id> session;
  ObjcRef<id> delegate;

  void ClearSessionObjectsLocked() {
    session.reset();
    delegate.reset();
  }

  void FinishAndEmit(NfcSessionStopReason reason, std::string message) {
    active.store(false, std::memory_order_release);
    NfcManager* mgr = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      mgr = manager;
      ClearSessionObjectsLocked();
    }
    if (!stop_emitted.exchange(true, std::memory_order_acq_rel) && mgr) {
      nfc_internal::Access::EmitSessionStoppedAsync(mgr, reason, std::move(message));
    }
  }

  void InvalidateAfterCompletion(bool success, const std::string& error_message) {
    if (@available(iOS 13.0, *)) {
      ObjcRef<id> active_session;
      {
        std::lock_guard<std::mutex> lock(mutex);
        active_session = session;
      }
      NFCNDEFReaderSession* nfc_session =
          static_cast<NFCNDEFReaderSession*>(active_session.get());
      if (nfc_session) {
        if (success || error_message.empty()) {
          [nfc_session invalidateSession];
        } else {
          [nfc_session invalidateSessionWithErrorMessage:ToNSString(error_message)];
        }
      }
    }
    FinishAndEmit(success ? NfcSessionStopReason::Completed : NfcSessionStopReason::SystemError,
                  success ? "" : error_message);
  }
};

}  // namespace
}  // namespace nativeapi

API_AVAILABLE(ios(13.0))
@interface NativeAPINfcReaderDelegate : NSObject <NFCNDEFReaderSessionDelegate> {
 @public
  std::shared_ptr<nativeapi::IosSessionState> state_;
}
@end

@implementation NativeAPINfcReaderDelegate

- (void)readerSessionDidBecomeActive:(NFCNDEFReaderSession*)session {
  (void)session;
}

- (void)readerSession:(NFCNDEFReaderSession*)session didInvalidateWithError:(NSError*)error {
  (void)session;
  auto state = state_;
  if (!state)
    return;
  const auto reason = nativeapi::MapInvalidationError(error);
  std::string message;
  if (reason != nativeapi::NfcSessionStopReason::Completed &&
      reason != nativeapi::NfcSessionStopReason::UserCancelled) {
    message = nativeapi::FromNSString(error.localizedDescription);
  }
  state->FinishAndEmit(reason, std::move(message));
}

- (void)readerSession:(NFCNDEFReaderSession*)session
       didDetectNDEFs:(NSArray<NFCNDEFMessage*>*)messages {
  auto state = state_;
  if (!state || !state->active.load(std::memory_order_acquire))
    return;

  std::vector<nativeapi::NfcNdefRecord> records;
  for (NFCNDEFMessage* message in messages) {
    auto converted = nativeapi::ConvertMessage(message);
    records.insert(records.end(), converted.begin(), converted.end());
  }

  auto tag = nativeapi::nfc_internal::Access::CreateTag(
      "", false, 0, std::move(records), nullptr);

  nativeapi::RunOnMainThread([state, tag = std::move(tag)]() mutable {
    if (!state->active.load(std::memory_order_acquire))
      return;
    nativeapi::NfcManager* mgr = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      mgr = state->manager;
    }
    if (mgr) {
      nativeapi::nfc_internal::Access::EmitTagDiscoveredSync(mgr, std::move(tag));
    }
    if (state->invalidate_after_first_read &&
        state->writes_in_flight.load(std::memory_order_acquire) == 0) {
      state->InvalidateAfterCompletion(true, "");
    }
  });
  (void)session;
}

- (void)readerSession:(NFCNDEFReaderSession*)session
        didDetectTags:(NSArray<__kindof id<NFCNDEFTag>>*)tags {
  auto state = state_;
  if (!state || !state->active.load(std::memory_order_acquire))
    return;
  if (tags.count == 0)
    return;

  if (tags.count > 1) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(500 * NSEC_PER_MSEC)),
                   dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                     if (state->active.load(std::memory_order_acquire)) {
                       [session restartPolling];
                     }
                   });
    return;
  }

  id<NFCNDEFTag> detected_tag = tags.firstObject;
  nativeapi::ObjcRef<id> retained_tag(static_cast<id>(detected_tag));
  nativeapi::ObjcRef<id> retained_session(static_cast<id>(session));

  [session connectToTag:detected_tag
      completionHandler:^(NSError* connect_error) {
        if (!state->active.load(std::memory_order_acquire))
          return;
        if (connect_error) {
          NATIVEAPI_LOG_WARN("NFC", "CoreNFC connectToTag failed: "
                                        << nativeapi::FromNSString(
                                               connect_error.localizedDescription));
          NFCNDEFReaderSession* s =
              static_cast<NFCNDEFReaderSession*>(retained_session.get());
          [s restartPolling];
          return;
        }

        id<NFCNDEFTag> tag_obj = static_cast<id<NFCNDEFTag>>(retained_tag.get());
        [tag_obj queryNDEFStatusWithCompletionHandler:^(NFCNDEFStatus status,
                                                        NSUInteger capacity,
                                                        NSError* query_error) {
          if (!state->active.load(std::memory_order_acquire))
            return;
          if (query_error) {
            NATIVEAPI_LOG_WARN("NFC", "CoreNFC queryNDEFStatus failed: "
                                          << nativeapi::FromNSString(
                                                 query_error.localizedDescription));
            NFCNDEFReaderSession* s =
                static_cast<NFCNDEFReaderSession*>(retained_session.get());
            [s restartPolling];
            return;
          }

          const bool writable = (status == NFCNDEFStatusReadWrite);
          const int max_capacity =
              static_cast<int>(std::min<NSUInteger>(capacity, static_cast<NSUInteger>(INT_MAX)));
          const std::string uid_hex = nativeapi::ExtractTagUidHex(tag_obj);

          auto finish_tag = [state, retained_tag, retained_session, uid_hex, writable,
                             max_capacity](std::vector<nativeapi::NfcNdefRecord> records) {
            auto writer = [state, retained_tag](
                              const std::vector<nativeapi::NfcNdefRecord>& to_write,
                              std::function<void(bool)> callback) {
              std::vector<nativeapi::nfc_internal::RawNdefRecord> raw_records;
              if (!state->active.load(std::memory_order_acquire) ||
                  !nativeapi::nfc_internal::ResolveRecordsBytes(to_write, raw_records)) {
                nativeapi::nfc_internal::DeliverWriteCallback(std::move(callback), false);
                return;
              }

              state->writes_in_flight.fetch_add(1, std::memory_order_acq_rel);
              auto shared_cb =
                  std::make_shared<std::function<void(bool)>>(std::move(callback));

              @autoreleasepool {
                NSMutableArray<NFCNDEFPayload*>* payloads =
                    [NSMutableArray arrayWithCapacity:raw_records.size()];
                for (const auto& raw : raw_records) {
                  NFCNDEFPayload* payload = [[NFCNDEFPayload alloc]
                      initWithFormat:nativeapi::ToCoreNfcTnf(raw.tnf)
                                type:nativeapi::ToNSData(raw.type)
                          identifier:nativeapi::ToNSData(raw.id)
                             payload:nativeapi::ToNSData(raw.payload)];
                  if (payload) {
                    [payloads addObject:payload];
                    nativeapi::AutoreleaseObj(payload);
                  }
                }
                NFCNDEFMessage* message =
                    nativeapi::AutoreleaseObj([[NFCNDEFMessage alloc] initWithNDEFRecords:payloads]);
                id<NFCNDEFTag> write_tag = static_cast<id<NFCNDEFTag>>(retained_tag.get());
                [write_tag writeNDEF:message
                    completionHandler:^(NSError* write_error) {
                      const bool ok = (write_error == nil);
                      if (!ok) {
                        NATIVEAPI_LOG_WARN("NFC", "CoreNFC writeNDEF failed: "
                                                      << nativeapi::FromNSString(
                                                             write_error.localizedDescription));
                      }
                      const int remaining =
                          state->writes_in_flight.fetch_sub(1, std::memory_order_acq_rel) - 1;
                      nativeapi::nfc_internal::DeliverWriteCallback(
                          [shared_cb](bool result) {
                            if (shared_cb && *shared_cb) {
                              (*shared_cb)(result);
                            }
                          },
                          ok);
                      if (state->invalidate_after_first_read && remaining <= 0 &&
                          state->active.load(std::memory_order_acquire)) {
                        state->InvalidateAfterCompletion(
                            ok, ok ? "" : nativeapi::FromNSString(write_error.localizedDescription));
                      }
                    }];
              }
            };

            auto tag = nativeapi::nfc_internal::Access::CreateTag(
                uid_hex, writable, max_capacity, std::move(records), std::move(writer));

            nativeapi::RunOnMainThread([state, tag = std::move(tag)]() mutable {
              if (!state->active.load(std::memory_order_acquire))
                return;
              nativeapi::NfcManager* mgr = nullptr;
              {
                std::lock_guard<std::mutex> lock(state->mutex);
                mgr = state->manager;
              }
              if (mgr) {
                nativeapi::nfc_internal::Access::EmitTagDiscoveredSync(mgr, std::move(tag));
              }
              if (state->invalidate_after_first_read &&
                  state->writes_in_flight.load(std::memory_order_acquire) == 0) {
                state->InvalidateAfterCompletion(true, "");
              }
            });
          };

          if (status == NFCNDEFStatusNotSupported) {
            finish_tag({});
            return;
          }

          [tag_obj readNDEFWithCompletionHandler:^(NFCNDEFMessage* message, NSError* read_error) {
            if (!state->active.load(std::memory_order_acquire))
              return;
            if (read_error &&
                !(read_error.domain == NFCErrorDomain &&
                  read_error.code == NFCNdefReaderSessionErrorZeroLengthMessage)) {
              NATIVEAPI_LOG_WARN("NFC", "CoreNFC readNDEF returned error: "
                                            << nativeapi::FromNSString(
                                                   read_error.localizedDescription));
              finish_tag({});
              return;
            }
            finish_tag(nativeapi::ConvertMessage(message));
          }];
        }];
      }];
}

@end

namespace nativeapi {

struct NfcManager::Impl::Platform {
  std::mutex mutex;
  std::shared_ptr<IosSessionState> current_session;
};

bool NfcManager::IsSupported() {
  return IsCoreNfcRuntimeAvailable();
}

bool NfcManager::IsNdefWriteSupported() {
  return IsCoreNfcRuntimeAvailable();
}

NfcManager::Impl::Impl(NfcManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

NfcManager::Impl::~Impl() {
  StopTagSession();
}

bool NfcManager::Impl::IsEnabled() const {
  return IsCoreNfcRuntimeAvailable();
}

bool NfcManager::Impl::StartTagSession(const std::string& alert_message,
                                       bool invalidate_after_first_read) {
  if (!IsCoreNfcRuntimeAvailable())
    return false;

  if (@available(iOS 13.0, *)) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->current_session &&
        platform->current_session->active.load(std::memory_order_acquire)) {
      return false;
    }

    @autoreleasepool {
      auto state = std::make_shared<IosSessionState>();
      state->active.store(true, std::memory_order_release);
      state->invalidate_after_first_read = invalidate_after_first_read;
      state->manager = owner;

      NativeAPINfcReaderDelegate* delegate =
          AutoreleaseObj([[NativeAPINfcReaderDelegate alloc] init]);
      delegate->state_ = state;

      dispatch_queue_t queue =
          dispatch_queue_create("org.libnativeapi.nfc", DISPATCH_QUEUE_SERIAL);
      NFCNDEFReaderSession* session = AutoreleaseObj(
          [[NFCNDEFReaderSession alloc] initWithDelegate:delegate
                                                   queue:queue
                                invalidateAfterFirstRead:invalidate_after_first_read ? YES : NO]);
#if !__has_feature(objc_arc)
      dispatch_release(queue);
#endif
      if (!session)
        return false;

      if (!alert_message.empty()) {
        session.alertMessage = ToNSString(alert_message);
      }

      {
        std::lock_guard<std::mutex> state_lock(state->mutex);
        state->delegate.reset(static_cast<id>(delegate));
        state->session.reset(static_cast<id>(session));
      }
      platform->current_session = state;
      [session beginSession];
      return true;
    }
  }
  return false;
}

void NfcManager::Impl::SetSessionAlertMessage(const std::string& alert_message) {
  if (@available(iOS 13.0, *)) {
    std::shared_ptr<IosSessionState> state;
    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      state = platform->current_session;
    }
    if (!state || !state->active.load(std::memory_order_acquire))
      return;

    ObjcRef<id> active_session;
    {
      std::lock_guard<std::mutex> state_lock(state->mutex);
      active_session = state->session;
    }
    NFCNDEFReaderSession* nfc_session =
        static_cast<NFCNDEFReaderSession*>(active_session.get());
    if (nfc_session) {
      @autoreleasepool {
        nfc_session.alertMessage = ToNSString(alert_message);
      }
    }
  }
}

void NfcManager::Impl::StopTagSession() {
  std::shared_ptr<IosSessionState> state;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    state = std::move(platform->current_session);
  }
  if (!state)
    return;
  if (!state->active.load(std::memory_order_acquire))
    return;

  state->InvalidateAfterCompletion(true, "");
}

bool NfcManager::Impl::IsSessionActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->current_session &&
         platform->current_session->active.load(std::memory_order_acquire);
}

}  // namespace nativeapi
