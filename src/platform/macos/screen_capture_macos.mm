#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <VideoToolbox/VideoToolbox.h>
#import <objc/runtime.h>

// Static-archive consumers (notably Cargo) do not inherit CMake's link flags.
// Attach this dependency to the capture object itself: unused capture code
// must not make older systems load ScreenCaptureKit. With an older deployment
// target its availability-annotated references make this a weak load command.
asm(".linker_option \"-framework\", \"ScreenCaptureKit\"");

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <utility>

#include "../../display.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../screen_capture_backend.h"
#include "../../screen_capturer.h"
#include "../../view.h"
#include "../../view_impl.h"
#include "../../window.h"
#include "capture_utils_macos.h"
#include "image_macos.h"

namespace nativeapi::detail {
namespace {
struct API_AVAILABLE(macos(14.0)) FrameMailbox {
  std::mutex mutex;
  std::condition_variable changed;
  std::shared_ptr<CaptureFrame> latest;
  std::string error;
  bool stopped = false;
  bool resizing = false;
  Obj<SCStreamConfiguration*> configuration;
};
}  // namespace
}  // namespace nativeapi::detail

API_AVAILABLE(macos(14.0))
@interface NativeAPICaptureOutput : NSObject <SCStreamOutput, SCStreamDelegate> {
 @public
  std::shared_ptr<nativeapi::detail::FrameMailbox> mailbox;
}
@end

@implementation NativeAPICaptureOutput
- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error {
  std::lock_guard<std::mutex> lock(mailbox->mutex);
  if (!mailbox->stopped) {
    mailbox->error = nativeapi::ToStdString(error.localizedDescription);
    if (mailbox->error.empty()) mailbox->error = "Screen capture stopped unexpectedly";
    NATIVEAPI_LOG_ERROR("ScreenCapturer", "SCStream stopped with error: " << mailbox->error);
  }
  mailbox->changed.notify_all();
}
- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample
       ofType:(SCStreamOutputType)type {
  using namespace nativeapi::detail;
  @autoreleasepool {
    if (type != SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample)) return;
    try {
      NSArray* attachments = (__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(sample, false);
      NSDictionary* info = attachments.firstObject;
      NSNumber* status = info[SCStreamFrameInfoStatus];
      if (!status || status.integerValue != SCFrameStatusComplete) return;
      CVPixelBufferRef pixels = CMSampleBufferGetImageBuffer(sample);
      if (!pixels || CVPixelBufferGetPixelFormatType(pixels) != kCVPixelFormatType_32BGRA) return;
      int width = int(CVPixelBufferGetWidth(pixels)), height = int(CVPixelBufferGetHeight(pixels));
      if (width <= 0 || height <= 0 || width > 32768 || height > 32768) return;
      {
        std::lock_guard<std::mutex> lock(mailbox->mutex);
        if (mailbox->stopped || mailbox->resizing) return;
      }
      // Keep capture at source resolution after a window/display size change.
      CGRect screen = CGRectZero;
      NSDictionary* screenValue = info[SCStreamFrameInfoScreenRect];
      double scale = [info[SCStreamFrameInfoScaleFactor] doubleValue];
      if (screenValue && CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)screenValue, &screen)
          && scale > 0) {
        int next_width = int(std::ceil(screen.size.width * scale));
        int next_height = int(std::ceil(screen.size.height * scale));
        if (next_width > 0 && next_height > 0 && next_width <= 32768 && next_height <= 32768 &&
            (next_width != width || next_height != height)) {
          auto state = mailbox;
          SCStreamConfiguration* config = nil;
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->stopped || state->resizing) return;
            state->resizing = true;
            config = state->configuration.get();
            config.width = next_width;
            config.height = next_height;
          }
          [stream updateConfiguration:config completionHandler:^(NSError* error) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->resizing = false;
            if (error && !state->stopped) state->error = nativeapi::ToStdString(error.localizedDescription);
            state->changed.notify_all();
          }];
          return;
        }
      }
      auto frame = std::make_shared<CaptureFrame>();
      frame->width = width;
      frame->height = height;
      frame->time = CaptureClock::now();
      frame->pixels.resize(size_t(width) * height * 4);
      if (CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return;
      auto bytes = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pixels));
      size_t stride = CVPixelBufferGetBytesPerRow(pixels);
      for (int y = 0; y < height; ++y)
        std::memcpy(frame->pixels.data() + size_t(y) * width * 4, bytes + size_t(y) * stride, size_t(width) * 4);
      CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
      std::lock_guard<std::mutex> lock(mailbox->mutex);
      if (!mailbox->stopped) mailbox->latest = std::move(frame);
      mailbox->changed.notify_all();
    } catch (...) {
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "Exception copying captured frame");
      std::lock_guard<std::mutex> lock(mailbox->mutex);
      mailbox->error = "Cannot copy the captured frame";
      mailbox->changed.notify_all();
    }
  }
}
@end

namespace nativeapi::detail {
namespace {
class API_AVAILABLE(macos(14.0)) MacStream : public CaptureStream {
 public:
  explicit MacStream(SCContentFilter* filter, const ScreenCaptureOptions& options, double fps)
      : mailbox_(std::make_shared<FrameMailbox>()) {
    @autoreleasepool {
      auto config = Autorelease([[SCStreamConfiguration alloc] init]);
      config.width = size_t(std::ceil(filter.contentRect.size.width * filter.pointPixelScale));
      config.height = size_t(std::ceil(filter.contentRect.size.height * filter.pointPixelScale));
      config.pixelFormat = kCVPixelFormatType_32BGRA;
      config.colorSpaceName = kCGColorSpaceSRGB;
      config.showsCursor = options.include_cursor;
      config.ignoreShadowsSingleWindow = YES;
      config.queueDepth = 3;
      config.minimumFrameInterval = CMTimeMakeWithSeconds(1.0 / fps, 1000000);
      if (@available(macOS 15.0, *)) config.captureDynamicRange = SCCaptureDynamicRangeSDR;
      mailbox_->configuration = Obj<SCStreamConfiguration*>(config);
      output_ = Obj<NativeAPICaptureOutput*>(Autorelease([[NativeAPICaptureOutput alloc] init]));
      output_.get()->mailbox = mailbox_;
      stream_ = Obj<SCStream*>(Autorelease([[SCStream alloc] initWithFilter:filter
          configuration:config delegate:output_.get()]));
      queue_ = dispatch_queue_create("org.libnativeapi.screen-capture", DISPATCH_QUEUE_SERIAL);
    }
  }
  bool Start(const std::atomic<bool>& cancel, std::string& error) {
    @autoreleasepool {
      NSError* failure = nil;
      if (![stream_.get() addStreamOutput:output_.get() type:SCStreamOutputTypeScreen
          sampleHandlerQueue:queue_ error:&failure]) {
        error = ToStdString(failure.localizedDescription);
        NATIVEAPI_LOG_ERROR("ScreenCapturer", "SCStream addStreamOutput failed: " << error);
        return false;
      }
      auto completion = std::make_shared<Completion>();
      [stream_.get() startCaptureWithCompletionHandler:^(NSError* failure) { completion->Complete(failure); }];
      return completion->Wait(cancel, error);
    }
  }
  std::shared_ptr<CaptureFrame> NextFrame(int timeout, std::string& error) override {
    std::unique_lock<std::mutex> lock(mailbox_->mutex);
    mailbox_->changed.wait_for(lock, std::chrono::milliseconds(timeout), [&] {
      return mailbox_->latest || !mailbox_->error.empty() || mailbox_->stopped;
    });
    error = mailbox_->error;
    return error.empty() ? std::exchange(mailbox_->latest, nullptr) : nullptr;
  }
  bool Stop(std::string& error) override {
    @autoreleasepool {
      { std::lock_guard<std::mutex> lock(mailbox_->mutex);
        if (mailbox_->stopped) return true;
        mailbox_->stopped = true;
        mailbox_->latest.reset();
      }
      auto completion = std::make_shared<Completion>();
      [stream_.get() stopCaptureWithCompletionHandler:^(NSError* failure) { completion->Complete(failure); }];
      std::atomic<bool> never_cancel{false};
      return completion->Wait(never_cancel, error);
    }
  }
  ~MacStream() override {
    std::string ignored;
    Stop(ignored);
#if !__has_feature(objc_arc)
    if (queue_) dispatch_release(queue_);
#endif
  }
 private:
  std::shared_ptr<FrameMailbox> mailbox_;
  Obj<NativeAPICaptureOutput*> output_;
  Obj<SCStream*> stream_;
  dispatch_queue_t queue_ = nullptr;
};

class API_AVAILABLE(macos(14.0)) MacTarget : public CaptureTarget {
 public:
  CaptureSourceType kind = CaptureSourceType::None;
  uint32_t identity = 0;
  std::shared_ptr<Display> display;
  std::shared_ptr<Window> window;
  Obj<SCContentFilter*> selected;
  std::shared_ptr<void> picker_lifetime;
  CaptureSourceType Type() const override {
    if (display && !CGDisplayIsActive(identity)) return CaptureSourceType::None;
    if (window && !window->GetNativeObject()) return CaptureSourceType::None;
    return kind;
  }
  bool MatchesNativeWindow(void* native_window) const override {
    if (!native_window || Type() != CaptureSourceType::Window) return false;
    NSWindow* candidate = (__bridge NSWindow*)native_window;
    if (!candidate || candidate.windowNumber <= 0) return false;
    const uint32_t candidate_id = static_cast<uint32_t>(candidate.windowNumber);
    if (identity != 0) {
      return identity == candidate_id;
    }
    if (@available(macOS 15.2, *)) {
      if (selected.get() && selected.get().includedWindows.count == 1) {
        return selected.get().includedWindows.firstObject.windowID == candidate_id;
      }
    }
    return false;
  }
  std::string Name() const override {
    if (Type() == CaptureSourceType::None) return {};
    if (display) return display->GetName();
    if (window) return window->GetTitle();
    if (@available(macOS 15.2, *)) {
      if (kind == CaptureSourceType::Window)
        return ToStdString(selected.get().includedWindows.firstObject.title);
    }
    return {};
  }
  std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions& options, double fps,
      const std::atomic<bool>& cancel, std::string& error) override {
    @autoreleasepool {
      Obj<SCContentFilter*> filter = selected;
      if (!filter.get()) {
        auto completion = std::make_shared<ContentCompletion>();
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:NO
            completionHandler:^(SCShareableContent* content, NSError* failure) {
              completion->content = Obj<SCShareableContent*>(content);
              completion->Complete(failure);
            }];
        if (!completion->Wait(cancel, error)) return nullptr;
        if (kind == CaptureSourceType::Display) {
          NSMutableArray<SCRunningApplication*>* excluded_apps = [NSMutableArray array];
          if (options.exclude_own_windows) {
            const pid_t self_pid = getpid();
            for (SCRunningApplication* app in completion->content.get().applications) {
              if (app.processID == self_pid) [excluded_apps addObject:app];
            }
          }
          for (SCDisplay* item in completion->content.get().displays) {
            if (item.displayID == identity) {
              filter = Obj<SCContentFilter*>(Autorelease(
                  excluded_apps.count > 0
                      ? [[SCContentFilter alloc] initWithDisplay:item
                                           excludingApplications:excluded_apps
                                                exceptingWindows:@[]]
                      : [[SCContentFilter alloc] initWithDisplay:item excludingWindows:@[]]));
            }
          }
        } else {
          for (SCWindow* item in completion->content.get().windows)
            if (item.windowID == identity) filter = Obj<SCContentFilter*>(Autorelease(
                [[SCContentFilter alloc] initWithDesktopIndependentWindow:item]));
        }
      }
      if (!filter.get()) { error = "The capture target no longer exists"; return nullptr; }
      auto stream = std::make_unique<MacStream>(filter.get(), options, fps);
      if (!stream->Start(cancel, error)) return nullptr;
      return stream;
    }
  }
};

class MacEncoder : public CaptureEncoder {
 public:
  Obj<AVAssetWriter*> writer;
  Obj<AVAssetWriterInput*> input;
  Obj<AVAssetWriterInputPixelBufferAdaptor*> adaptor;
  CVPixelBufferRef last_buffer = nullptr;
  double last_time = -1;
  bool finished = false;
  bool WaitReady(std::string& error) {
    auto deadline = CaptureClock::now() + std::chrono::seconds(10);
    while (!input.get().readyForMoreMediaData && writer.get().status == AVAssetWriterStatusWriting &&
           CaptureClock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (!input.get().readyForMoreMediaData) {
      error = "Video encoder stalled: " + ToStdString(writer.get().error.localizedDescription);
      return false;
    }
    return true;
  }
  bool Append(const CaptureFrame& frame, double seconds, std::string& error) override {
    @autoreleasepool {
      if (!WaitReady(error)) return false;
      CVPixelBufferRef buffer = nullptr;
      if (CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, adaptor.get().pixelBufferPool,
          &buffer) != kCVReturnSuccess) { error = "Cannot allocate encoder pixels"; return false; }
      CVPixelBufferLockBaseAddress(buffer, 0);
      auto bytes = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
      auto stride = CVPixelBufferGetBytesPerRow(buffer);
      for (int y = 0; y < frame.height; ++y)
        std::memcpy(bytes + size_t(y) * stride,
            frame.pixels.data() + size_t(y) * frame.width * 4, size_t(frame.width) * 4);
      CVPixelBufferUnlockBaseAddress(buffer, 0);
      bool ok = [adaptor.get() appendPixelBuffer:buffer
                            withPresentationTime:CMTimeMakeWithSeconds(seconds, 1000000)];
      if (!ok) {
        CVPixelBufferRelease(buffer);
        error = ToStdString(writer.get().error.localizedDescription);
        return false;
      }
      // Retain the already-populated CVPixelBufferRef for the optional trailing
      // sample in Finish() instead of deep-copying the full CaptureFrame every frame.
      if (last_buffer) {
        CVPixelBufferRelease(last_buffer);
      }
      last_buffer = buffer;
      last_time = seconds;
      return true;
    }
  }
  bool Finish(double end, std::string& error) override {
    @autoreleasepool {
      // A trailing sample makes static scenes cover the full requested duration.
      if (last_buffer && end > last_time + 0.002) {
        if (!WaitReady(error)) return false;
        if (![adaptor.get() appendPixelBuffer:last_buffer
                         withPresentationTime:CMTimeMakeWithSeconds(end - 0.001, 1000000)]) {
          error = ToStdString(writer.get().error.localizedDescription);
          return false;
        }
      }
      if (last_buffer) {
        CVPixelBufferRelease(last_buffer);
        last_buffer = nullptr;
      }
      [writer.get() endSessionAtSourceTime:CMTimeMakeWithSeconds(end, 1000000)];
      [input.get() markAsFinished];
      auto completion = std::make_shared<Completion>();
      Obj<AVAssetWriter*> retained = writer;
      [writer.get() finishWritingWithCompletionHandler:^{ completion->Complete(retained.get().error); }];
      std::atomic<bool> never_cancel{false};
      finished = completion->Wait(never_cancel, error) && writer.get().status == AVAssetWriterStatusCompleted;
      return finished;
    }
  }
  ~MacEncoder() override {
    if (last_buffer) {
      CVPixelBufferRelease(last_buffer);
      last_buffer = nullptr;
    }
    @autoreleasepool { if (!finished) [writer.get() cancelWriting]; }
  }
};
}  // namespace
}  // namespace nativeapi::detail

API_AVAILABLE(macos(14.0))
@interface NativeAPICapturePicker : NSObject <SCContentSharingPickerObserver> {
 @public
  std::function<void(bool, SCContentFilter*)> completion;
}
@end
@implementation NativeAPICapturePicker
- (void)contentSharingPicker:(SCContentSharingPicker*)picker didCancelForStream:(SCStream*)stream {
  if (!stream && completion) completion(true, nil);
}
- (void)contentSharingPicker:(SCContentSharingPicker*)picker didUpdateWithFilter:(SCContentFilter*)filter
                  forStream:(SCStream*)stream {
  if (!stream && completion) completion(true, filter);
}
- (void)contentSharingPickerStartDidFailWithError:(NSError*)error {
  NATIVEAPI_LOG_ERROR("ScreenCapturer",
                      "SCContentSharingPicker failed to start: "
                          << (error && error.localizedDescription
                                  ? [error.localizedDescription UTF8String]
                                  : "unknown"));
  if (completion) completion(false, nil);
}
@end

namespace nativeapi::detail {
namespace {
std::atomic<int> picker_users{0};
bool picker_was_active = false;
struct API_AVAILABLE(macos(14.0)) PickerLifetime {
  PickerLifetime() {
    if (picker_users.fetch_add(1) == 0) picker_was_active = SCContentSharingPicker.sharedPicker.active;
    SCContentSharingPicker.sharedPicker.active = YES;
  }
  ~PickerLifetime() {
    if (picker_users.fetch_sub(1) == 1) RunOnMainThread([] {
      if (picker_users.load() == 0) SCContentSharingPicker.sharedPicker.active = picker_was_active;
    });
  }
};
Obj<NativeAPICapturePicker*> pending_picker API_AVAILABLE(macos(14.0));
}  // namespace

bool CaptureBackendSupported() { if (@available(macOS 14.0, *)) return true; return false; }
bool CaptureDirectSupported(CaptureSourceType type) {
  return (type == CaptureSourceType::Display || type == CaptureSourceType::Window) &&
      CaptureBackendSupported();
}
bool CapturePickerSupported() { return CaptureBackendSupported(); }
bool CaptureEncodingSupported() {
  static const bool supported = [] {
    @autoreleasepool {
      if (!CaptureBackendSupported()) return false;
      CFArrayRef encoders = nullptr;
      if (VTCopyVideoEncoderList(nullptr, &encoders) != noErr || !encoders) return false;
      bool found = false;
      for (NSDictionary* encoder in (__bridge NSArray*)encoders) {
        if ([encoder[(__bridge NSString*)kVTVideoEncoderList_CodecType] unsignedIntValue] ==
            kCMVideoCodecType_H264) {
          found = true;
          break;
        }
      }
      CFRelease(encoders);
      return found;
    }
  }();
  return supported;
}
std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display> display) {
  if (!display) return nullptr;
  if (@available(macOS 14.0, *)) @autoreleasepool {
    NSScreen* screen = (__bridge NSScreen*)display->GetNativeObject();
    uint32_t identity = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    if (!identity || !CGDisplayIsActive(identity)) return nullptr;
    auto target = std::make_shared<MacTarget>();
    target->kind = CaptureSourceType::Display;
    target->identity = identity;
    target->display = std::move(display);
    return target;
  }
  return nullptr;
}
std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window> window) {
  if (!window) return nullptr;
  if (@available(macOS 14.0, *)) @autoreleasepool {
    NSWindow* native = (__bridge NSWindow*)window->GetNativeObject();
    if (!native || native.windowNumber <= 0) return nullptr;
    auto target = std::make_shared<MacTarget>();
    target->kind = CaptureSourceType::Window;
    target->identity = uint32_t(native.windowNumber);
    target->window = std::move(window);
    return target;
  }
  return nullptr;
}
API_AVAILABLE(macos(14.0))
static void PresentCapturePicker(const CaptureSourceSelectionOptions& options,
    std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) {
  @autoreleasepool {
    auto lifetime = std::make_shared<PickerLifetime>();
    SCContentSharingPicker* picker = SCContentSharingPicker.sharedPicker;
    Obj<SCContentSharingPickerConfiguration*> old(picker.defaultConfiguration);
    auto configuration = Autorelease([[SCContentSharingPickerConfiguration alloc] init]);
    configuration.allowedPickerModes = (options.allow_displays ? SCContentSharingPickerModeSingleDisplay : 0) |
        (options.allow_windows ? SCContentSharingPickerModeSingleWindow : 0);
    configuration.allowsChangingSelectedContent = NO;
    picker.defaultConfiguration = configuration;
    pending_picker = Obj<NativeAPICapturePicker*>(Autorelease([[NativeAPICapturePicker alloc] init]));
    pending_picker.get()->completion = [callback, lifetime, old](bool ok, SCContentFilter* filter) {
      Obj<SCContentFilter*> retained(filter);
      RunOnMainThread([callback, lifetime, old, ok, retained] {
        SCContentSharingPicker* picker = SCContentSharingPicker.sharedPicker;
        [picker removeObserver:pending_picker.get()];
        picker.defaultConfiguration = old.get();
        pending_picker = Obj<NativeAPICapturePicker*>();
        std::shared_ptr<MacTarget> target;
        if (retained.get()) {
          target = std::make_shared<MacTarget>();
          target->kind = retained.get().style == SCShareableContentStyleDisplay ?
              CaptureSourceType::Display : CaptureSourceType::Window;
          target->selected = retained;
          target->picker_lifetime = lifetime;
        }
        callback(ok, target);
      });
    };
    [picker addObserver:pending_picker.get()];
    @try {
      [picker present];
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("ScreenCapturer",
                          "Exception presenting SCContentSharingPicker: "
                              << (exception.reason ? [exception.reason UTF8String] : "unknown"));
      [picker removeObserver:pending_picker.get()];
      picker.defaultConfiguration = old.get();
      pending_picker = Obj<NativeAPICapturePicker*>();
      callback(false, nullptr);
    }
  }
}
void SelectCaptureTarget(const CaptureSourceSelectionOptions& options,
    std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) {
  if (@available(macOS 14.0, *)) {
    PresentCapturePicker(options, std::move(callback));
  } else {
    callback(false, nullptr);
  }
}
std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame& frame) {
  @autoreleasepool {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(const_cast<uint8_t*>(frame.pixels.data()),
        frame.width, frame.height, 8, size_t(frame.width) * 4, space,
        kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
    CGColorSpaceRelease(space);
    if (!context) return nullptr;
    CGImageRef cg_image = CGBitmapContextCreateImage(context);
    CGContextRelease(context);
    if (!cg_image) return nullptr;
    auto result = CreateImageFromCGImage(cg_image, "PNG");
    CGImageRelease(cg_image);
    return result;
  }
}
std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string& path, int width, int height,
    const ScreenRecordingOptions& options, std::string& error) {
  @autoreleasepool {
    auto encoder = std::make_unique<MacEncoder>();
    NSError* failure = nil;
    encoder->writer = Obj<AVAssetWriter*>(Autorelease([[AVAssetWriter alloc]
        initWithURL:[NSURL fileURLWithPath:ToNSString(path)] fileType:AVFileTypeMPEG4 error:&failure]));
    if (!encoder->writer.get()) {
      error = ToStdString(failure.localizedDescription);
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "AVAssetWriter init failed: " << error);
      return nullptr;
    }
    NSMutableDictionary* compression = [NSMutableDictionary dictionary];
    if (options.video_bitrate) compression[AVVideoAverageBitRateKey] = @(options.video_bitrate);
    compression[AVVideoExpectedSourceFrameRateKey] = @(options.frame_rate);
    NSDictionary* settings = @{ AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(width),
        AVVideoHeightKey: @(height), AVVideoCompressionPropertiesKey: compression,
        AVVideoColorPropertiesKey: @{ AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
          AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
          AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2 } };
    if (![encoder->writer.get() canApplyOutputSettings:settings forMediaType:AVMediaTypeVideo]) {
      error = "H.264 encoding settings are unsupported"; return nullptr;
    }
    encoder->input = Obj<AVAssetWriterInput*>([AVAssetWriterInput assetWriterInputWithMediaType:
        AVMediaTypeVideo outputSettings:settings]);
    encoder->input.get().expectsMediaDataInRealTime = YES;
    encoder->adaptor = Obj<AVAssetWriterInputPixelBufferAdaptor*>(
        [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:
            encoder->input.get() sourcePixelBufferAttributes:@{
              (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
              (id)kCVPixelBufferWidthKey: @(width), (id)kCVPixelBufferHeightKey: @(height),
              (id)kCVPixelBufferIOSurfacePropertiesKey: @{} }]);
    if (![encoder->writer.get() canAddInput:encoder->input.get()]) {
      error = "Cannot attach video encoder"; return nullptr;
    }
    [encoder->writer.get() addInput:encoder->input.get()];
    if (![encoder->writer.get() startWriting]) {
      error = ToStdString(encoder->writer.get().error.localizedDescription);
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "AVAssetWriter startWriting failed: " << error);
      return nullptr;
    }
    [encoder->writer.get() startSessionAtSourceTime:kCMTimeZero];
    return encoder;
  }
}

namespace {

const void* kViewCaptureWindowClosedKey = &kViewCaptureWindowClosedKey;

void EnsureMacWindowCloseObserver() {
  static dispatch_once_t once_token;
  dispatch_once(&once_token, ^{
    // Intentionally immortal observer: tracks NSWindowWillCloseNotification so
    // in-flight CaptureView requests distinguish a closed window
    // (WindowDestroyed) from an unshown or hidden window (Hidden).
    id observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSWindowWillCloseNotification
                    object:nil
                     queue:nil
                usingBlock:^(NSNotification* note) {
                  if ([note.object isKindOfClass:[NSWindow class]]) {
                    objc_setAssociatedObject(note.object, kViewCaptureWindowClosedKey, @YES,
                                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                  }
                }];
#if !__has_feature(objc_arc)
    [observer retain];
#else
    (void)observer;
#endif
  });
}

bool IsMacWindowClosed(NSWindow* window) {
  if (!window) {
    return true;
  }
  if (window.isVisible) {
    if (objc_getAssociatedObject(window, kViewCaptureWindowClosedKey) != nil) {
      objc_setAssociatedObject(window, kViewCaptureWindowClosedKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return false;
  }
  return objc_getAssociatedObject(window, kViewCaptureWindowClosedKey) != nil;
}

bool HasExpiredOwningWindow(const std::shared_ptr<View>& view) {
  if (!view) {
    return false;
  }
  View* root = ViewInternal::Of(*view).Root();
  return root != nullptr && ViewInternal::Of(*root).is_root && !view->GetWindow();
}

void SyncViewTransformsInChain(const std::shared_ptr<View>& view) {
  for (auto cur = view; cur; cur = cur->GetParent()) {
    const auto& impl = ViewInternal::Of(*cur);
    if (impl.scale_x == 1.0 && impl.scale_y == 1.0 && impl.rotation_degrees == 0.0) {
      continue;
    }
    NSView* cur_ns = (__bridge NSView*)cur->GetNativeObject();
    if (!cur_ns) {
      continue;
    }
    cur_ns.wantsLayer = YES;
    if (cur_ns.layer != nil) {
      const CGPoint anchor = cur_ns.layer.anchorPoint;
      const CGFloat cx = cur_ns.bounds.size.width * (0.5 - anchor.x);
      const CGFloat cy = cur_ns.bounds.size.height * (0.5 - anchor.y);
      const CGFloat radians = static_cast<CGFloat>(impl.rotation_degrees * M_PI / 180.0);
      CATransform3D t = CATransform3DMakeTranslation(cx, cy, 0.0);
      t = CATransform3DRotate(t, radians, 0.0, 0.0, 1.0);
      t = CATransform3DScale(t, static_cast<CGFloat>(impl.scale_x),
                             static_cast<CGFloat>(impl.scale_y), 1.0);
      t = CATransform3DTranslate(t, -cx, -cy, 0.0);
      cur_ns.layer.transform = t;
    }
  }
}

bool IsMacPermissionDeniedMessage(const std::string& error) {
  std::string lower = error;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower.find("declined") != std::string::npos ||
         lower.find("permission") != std::string::npos ||
         lower.find("not permitted") != std::string::npos ||
         lower.find("tcc") != std::string::npos ||
         lower.find("denied") != std::string::npos;
}

CGPoint ConvertTopDownPointToContent(NSView* src, NSView* content, CGPoint top_down_local) {
  CGPoint p = top_down_local;
  NSView* cur = src;
  while (cur != nil && cur != content) {
    NSView* sup = cur.superview;
    if (!sup) {
      break;
    }
    if (cur.layer != nil && !CATransform3DIsIdentity(cur.layer.transform) &&
        CATransform3DIsAffine(cur.layer.transform)) {
      const CGRect lb = cur.layer.bounds;
      const CGPoint p_layer = CGPointMake(
          lb.origin.x + p.x,
          cur.layer.geometryFlipped ? (lb.origin.y + p.y)
                                    : (lb.origin.y + lb.size.height - p.y));
      const CGPoint anchor = CGPointMake(
          lb.origin.x + lb.size.width * cur.layer.anchorPoint.x,
          lb.origin.y + lb.size.height * cur.layer.anchorPoint.y);
      const CGAffineTransform aff = CATransform3DGetAffineTransform(cur.layer.transform);
      const CGPoint delta = CGPointApplyAffineTransform(
          CGPointMake(p_layer.x - anchor.x, p_layer.y - anchor.y), aff);
      const CGPoint p_trans = CGPointMake(anchor.x + delta.x, anchor.y + delta.y);
      p = CGPointMake(
          p_trans.x - lb.origin.x,
          cur.layer.geometryFlipped ? (p_trans.y - lb.origin.y)
                                    : (lb.size.height - (p_trans.y - lb.origin.y)));
    }
    const NSRect b = cur.bounds;
    const NSPoint p_view = NSMakePoint(
        b.origin.x + p.x,
        cur.isFlipped ? (b.origin.y + p.y) : (b.origin.y + b.size.height - p.y));
    const NSPoint in_sup = [cur convertPoint:p_view toView:sup];
    const NSRect sb = sup.bounds;
    p = CGPointMake(
        in_sup.x - sb.origin.x,
        sup.isFlipped ? (in_sup.y - sb.origin.y)
                      : (sb.size.height - (in_sup.y - sb.origin.y)));
    cur = sup;
  }
  return p;
}

CGPoint ConvertNativePointToContentTopDown(NSView* src, NSView* content, CGPoint native_pt) {
  CGPoint top_down_local = CGPointZero;
  if (src.layer != nil) {
    const CGRect lb = src.layer.bounds;
    top_down_local = CGPointMake(
        native_pt.x - lb.origin.x,
        src.layer.geometryFlipped ? (native_pt.y - lb.origin.y)
                                  : (lb.size.height - (native_pt.y - lb.origin.y)));
  } else {
    const NSRect b = src.bounds;
    top_down_local = CGPointMake(
        native_pt.x - b.origin.x,
        src.isFlipped ? (native_pt.y - b.origin.y)
                      : (b.size.height - (native_pt.y - b.origin.y)));
  }
  return ConvertTopDownPointToContent(src, content, top_down_local);
}

Rectangle ComputeTopDownBoundsInContent(NSView* src, NSView* content, const Rectangle& local_rect) {
  const CGPoint corners[4] = {
      ConvertTopDownPointToContent(src, content, CGPointMake(local_rect.x, local_rect.y)),
      ConvertTopDownPointToContent(
          src, content, CGPointMake(local_rect.x + local_rect.width, local_rect.y)),
      ConvertTopDownPointToContent(
          src, content, CGPointMake(local_rect.x, local_rect.y + local_rect.height)),
      ConvertTopDownPointToContent(
          src, content,
          CGPointMake(local_rect.x + local_rect.width, local_rect.y + local_rect.height)),
  };
  double min_x = corners[0].x, max_x = corners[0].x;
  double min_y = corners[0].y, max_y = corners[0].y;
  for (int i = 1; i < 4; ++i) {
    min_x = std::min(min_x, static_cast<double>(corners[i].x));
    max_x = std::max(max_x, static_cast<double>(corners[i].x));
    min_y = std::min(min_y, static_cast<double>(corners[i].y));
    max_y = std::max(max_y, static_cast<double>(corners[i].y));
  }
  return Rectangle{min_x, min_y, std::max(0.0, max_x - min_x), std::max(0.0, max_y - min_y)};
}

struct MacResolvedView {
  NSView* ns_view = nil;
  NSWindow* ns_window = nil;
  NSView* content_view = nil;
  Rectangle local_region = {0, 0, 0, 0};
  Rectangle effective_content_rect = {0, 0, 0, 0};
  Rectangle pixel_rect = {0, 0, 0, 0};
  double scale_factor = 1.0;
};

ViewCaptureStatus ResolveMacView(const std::shared_ptr<View>& view,
                                 const ViewCaptureOptions& options,
                                 bool was_mounted,
                                 MacResolvedView& out,
                                 std::string& error) {
  EnsureMacWindowCloseObserver();
  NSView* ns_view = view ? (__bridge NSView*)view->GetNativeObject() : nil;
  NSWindow* ns_window = ns_view ? ns_view.window : nil;
  NSView* content_view = ns_window ? ns_window.contentView : nil;
  if (!ns_view || !ns_window || !content_view || IsMacWindowClosed(ns_window) ||
      HasExpiredOwningWindow(view)) {
    error = was_mounted ? "The owning window was destroyed before capture completed"
                        : "Target view is not mounted in a window";
    return was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted;
  }
  if (!ns_window.isVisible || ns_window.isMiniaturized || ns_view.isHiddenOrHasHiddenAncestor) {
    error = "Target view or its owning window is hidden or minimized";
    return ViewCaptureStatus::Hidden;
  }
  for (auto cur = view; cur; cur = cur->GetParent()) {
    if (!cur->IsVisible()) {
      error = "Target view or an ancestor view is hidden";
      return ViewCaptureStatus::Hidden;
    }
  }

  [ns_window layoutIfNeeded];
  [ns_view layoutSubtreeIfNeeded];
  SyncViewTransformsInChain(view);

  const Size view_size{static_cast<double>(ns_view.bounds.size.width),
                       static_cast<double>(ns_view.bounds.size.height)};
  const ViewCaptureStatus region_status =
      ResolveViewLocalRegion(view_size, options, out.local_region, error);
  if (region_status != ViewCaptureStatus::Succeeded) {
    return region_status;
  }

  Rectangle effective = ComputeTopDownBoundsInContent(ns_view, content_view, out.local_region);
  if (effective.width <= 0.0 || effective.height <= 0.0) {
    error = "Target view resolved to an empty bounds rectangle";
    return ViewCaptureStatus::EmptyRegion;
  }

  if (options.clip_to_ancestors) {
    for (NSView* anc = ns_view.superview; anc != nil; anc = anc.superview) {
      const BOOL clips = (anc == content_view) || [anc isKindOfClass:[NSClipView class]] ||
                         [anc isKindOfClass:[NSScrollView class]] ||
                         (anc.wantsLayer && anc.layer != nil && anc.layer.masksToBounds);
      if (clips) {
        const Rectangle anc_local{0.0, 0.0, static_cast<double>(anc.bounds.size.width),
                                  static_cast<double>(anc.bounds.size.height)};
        const Rectangle anc_in_content =
            ComputeTopDownBoundsInContent(anc, content_view, anc_local);
        if (!IntersectLogicalRect(effective, anc_in_content, effective)) {
          error = "Target view is completely clipped by an ancestor or scroll viewport";
          return ViewCaptureStatus::EmptyRegion;
        }
      }
      if (anc == content_view) {
        break;
      }
    }
  }

  const double scale = ns_window.backingScaleFactor > 0.0
                           ? static_cast<double>(ns_window.backingScaleFactor)
                           : 1.0;
  int surf_w = 0;
  int surf_h = 0;
  if (options.clip_to_ancestors) {
    surf_w = std::max(1, static_cast<int>(std::ceil(content_view.bounds.size.width * scale - 1e-9)));
    surf_h = std::max(1, static_cast<int>(std::ceil(content_view.bounds.size.height * scale - 1e-9)));
  }
  if (!LogicalRectToPixelRect(effective, scale, surf_w, surf_h, out.pixel_rect)) {
    error = "Target view rounded to an empty pixel region";
    return ViewCaptureStatus::EmptyRegion;
  }

  out.ns_view = ns_view;
  out.ns_window = ns_window;
  out.content_view = content_view;
  out.effective_content_rect = effective;
  out.scale_factor = scale;
  return ViewCaptureStatus::Succeeded;
}

}  // namespace

bool CaptureViewBackendSupported(ViewBackend backend, ViewCaptureMethod method) {
  if (backend != ViewBackend::Native) {
    return false;
  }
  if (method == ViewCaptureMethod::Auto || method == ViewCaptureMethod::DirectSnapshot) {
    return true;
  }
  if (method == ViewCaptureMethod::WindowCrop) {
    return CaptureBackendSupported();
  }
  return false;
}

bool IsViewMountedNow(const std::shared_ptr<View>& view) {
  if (!view) {
    return false;
  }
  @autoreleasepool {
    EnsureMacWindowCloseObserver();
    NSView* ns_view = (__bridge NSView*)view->GetNativeObject();
    NSWindow* ns_window = ns_view ? ns_view.window : nil;
    return ns_view != nil && ns_window != nil && ns_window.contentView != nil &&
           !IsMacWindowClosed(ns_window) && !HasExpiredOwningWindow(view);
  }
}

void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)> set_cancel_hook,
    std::function<void(ViewCaptureResult)> finish) {
  @autoreleasepool {
    auto fail = [&](ViewCaptureStatus status, const std::string& message) {
      ViewCaptureResult r;
      r.status = status;
      r.method = resolved_method;
      r.view_backend = ViewBackend::Native;
      r.error_message = message;
      finish(std::move(r));
    };

    if (cancel->load()) {
      fail(ViewCaptureStatus::Cancelled, "View capture was cancelled");
      return;
    }

    MacResolvedView resolved;
    std::string error;
    const ViewCaptureStatus status = ResolveMacView(view, options, was_mounted, resolved, error);
    if (status != ViewCaptureStatus::Succeeded) {
      fail(status, error);
      return;
    }

    if (resolved_method == ViewCaptureMethod::DirectSnapshot) {
      const int px_w = static_cast<int>(resolved.pixel_rect.width);
      const int px_h = static_cast<int>(resolved.pixel_rect.height);
      std::vector<uint8_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4, 0);
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      if (!space) {
        fail(ViewCaptureStatus::Failed, "Failed to create sRGB color space");
        return;
      }
      CGContextRef ctx = CGBitmapContextCreate(
          pixels.data(), static_cast<size_t>(px_w), static_cast<size_t>(px_h), 8,
          static_cast<size_t>(px_w) * 4, space,
          kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
      CGColorSpaceRelease(space);
      if (!ctx) {
        fail(ViewCaptureStatus::Failed, "Failed to create offscreen bitmap context");
        return;
      }

      // Map top-down contentView logical coordinates onto bitmap pixels.
      CGContextTranslateCTM(ctx, -resolved.pixel_rect.x, resolved.pixel_rect.y + px_h);
      CGContextScaleCTM(ctx, resolved.scale_factor, -resolved.scale_factor);
      CGContextClipToRect(
          ctx, CGRectMake(resolved.effective_content_rect.x, resolved.effective_content_rect.y,
                          resolved.effective_content_rect.width,
                          resolved.effective_content_rect.height));

      const double alpha = std::clamp(static_cast<double>(resolved.ns_view.alphaValue), 0.0, 1.0);
      if (alpha > 0.0) {
        const CGPoint native_origin =
            resolved.ns_view.layer != nil
                ? resolved.ns_view.layer.bounds.origin
                : CGPointMake(resolved.ns_view.bounds.origin.x, resolved.ns_view.bounds.origin.y);
        const CGPoint o = ConvertNativePointToContentTopDown(
            resolved.ns_view, resolved.content_view, native_origin);
        const CGPoint ux = ConvertNativePointToContentTopDown(
            resolved.ns_view, resolved.content_view,
            CGPointMake(native_origin.x + 1.0, native_origin.y));
        const CGPoint uy = ConvertNativePointToContentTopDown(
            resolved.ns_view, resolved.content_view,
            CGPointMake(native_origin.x, native_origin.y + 1.0));
        const CGAffineTransform to_content =
            CGAffineTransformMake(ux.x - o.x, ux.y - o.y, uy.x - o.x, uy.y - o.y, o.x, o.y);

        CGContextSaveGState(ctx);
        if (alpha < 1.0) {
          CGContextSetAlpha(ctx, alpha);
          CGContextBeginTransparencyLayer(ctx, nullptr);
        }
        CGContextConcatCTM(ctx, to_content);

        if (resolved.ns_view.layer != nil) {
          [resolved.ns_view displayIfNeeded];
          [CATransaction flush];
          [resolved.ns_view.layer renderInContext:ctx];
        } else {
          const NSRect bounds = resolved.ns_view.bounds;
          const NSInteger rep_w =
              std::max<NSInteger>(1, static_cast<NSInteger>(std::ceil(bounds.size.width *
                                                                      resolved.scale_factor)));
          const NSInteger rep_h =
              std::max<NSInteger>(1, static_cast<NSInteger>(std::ceil(bounds.size.height *
                                                                      resolved.scale_factor)));
          NSBitmapImageRep* rep = Autorelease([[NSBitmapImageRep alloc]
              initWithBitmapDataPlanes:NULL
                            pixelsWide:rep_w
                            pixelsHigh:rep_h
                         bitsPerSample:8
                       samplesPerPixel:4
                              hasAlpha:YES
                              isPlanar:NO
                        colorSpaceName:NSCalibratedRGBColorSpace
                          bitmapFormat:0
                           bytesPerRow:0
                          bitsPerPixel:0]);
          if (rep) {
            rep.size = bounds.size;
            [resolved.ns_view cacheDisplayInRect:bounds toBitmapImageRep:rep];
            CGImageRef rep_cg = rep.CGImage;
            if (rep_cg) {
              CGContextSaveGState(ctx);
              if (resolved.ns_view.isFlipped) {
                CGContextTranslateCTM(ctx, 0.0, bounds.size.height);
                CGContextScaleCTM(ctx, 1.0, -1.0);
              }
              CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, bounds.size.width, bounds.size.height),
                                 rep_cg);
              CGContextRestoreGState(ctx);
            }
          }
        }

        if (alpha < 1.0) {
          CGContextEndTransparencyLayer(ctx);
        }
        CGContextRestoreGState(ctx);
      }

      CGImageRef cg_image = CGBitmapContextCreateImage(ctx);
      CGContextRelease(ctx);
      if (!cg_image) {
        fail(ViewCaptureStatus::Failed, "Failed to materialize offscreen view image");
        return;
      }
      auto image = CreateImageFromCGImage(cg_image, "PNG");
      CGImageRelease(cg_image);
      if (!image) {
        fail(ViewCaptureStatus::Failed, "Failed to wrap captured view image");
        return;
      }

      ViewCaptureResult result;
      result.status = ViewCaptureStatus::Succeeded;
      result.method = ViewCaptureMethod::DirectSnapshot;
      result.view_backend = ViewBackend::Native;
      result.image = std::move(image);
      result.pixel_size = Size{static_cast<double>(px_w), static_cast<double>(px_h)};
      result.scale_factor = resolved.scale_factor;
      result.pixel_format = ViewCapturePixelFormat::Bgra8Premultiplied;
      result.color_space = ViewCaptureColorSpace::Srgb;
      result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
      result.logical_bounds = resolved.effective_content_rect;
      result.pixel_bounds = resolved.pixel_rect;
      result.preserves_transparency = true;
      finish(std::move(result));
      return;
    }

    // ViewCaptureMethod::WindowCrop (authorized ScreenCaptureKit window capture + crop).
    if (!CaptureBackendSupported()) {
      fail(ViewCaptureStatus::Unsupported, "WindowCrop requires macOS 14 or newer");
      return;
    }
    const bool window_preserves_alpha = !resolved.ns_window.isOpaque;
    if (options.preserve_transparency && !window_preserves_alpha) {
      fail(ViewCaptureStatus::Unsupported,
           "Owning window is opaque; WindowCrop cannot preserve a transparent background");
      return;
    }
    if (!options.window_source && !ScreenCapturer::HasPermission()) {
      fail(ViewCaptureStatus::PermissionDenied,
           "Screen Recording permission is required for ViewCaptureMethod::WindowCrop");
      return;
    }
    if (resolved.ns_window.windowNumber <= 0) {
      fail(ViewCaptureStatus::Failed, "Owning window has no window server backing yet");
      return;
    }

    std::shared_ptr<CaptureLease> lease;
    std::shared_ptr<CaptureTarget> target;
    if (options.window_source) {
      lease = std::make_shared<CaptureLease>(options.window_source);
      if (!lease->target) {
        fail(ViewCaptureStatus::Failed, "Provided window_source is invalid or busy");
        return;
      }
      if (!lease->target->MatchesNativeWindow((__bridge void*)resolved.ns_window)) {
        lease.reset();
        fail(ViewCaptureStatus::Failed,
             "Provided window_source does not match the target view's owning window");
        return;
      }
      target = lease->target;
    } else if (@available(macOS 14.0, *)) {
      auto mac_target = std::make_shared<MacTarget>();
      mac_target->kind = CaptureSourceType::Window;
      mac_target->identity = static_cast<uint32_t>(resolved.ns_window.windowNumber);
      target = std::move(mac_target);
    }

    const NSRect win_frame = resolved.ns_window.frame;
    const NSRect content_in_win =
        [resolved.content_view convertRect:resolved.content_view.bounds toView:nil];
    const double content_offset_x = static_cast<double>(content_in_win.origin.x);
    const double content_offset_y =
        static_cast<double>(win_frame.size.height) -
        (static_cast<double>(content_in_win.origin.y) +
         static_cast<double>(content_in_win.size.height));
    const Rectangle win_logical_rect{
        content_offset_x + resolved.effective_content_rect.x,
        content_offset_y + resolved.effective_content_rect.y,
        resolved.effective_content_rect.width,
        resolved.effective_content_rect.height,
    };

    auto window_closed = std::make_shared<std::atomic<bool>>(false);
    id close_observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSWindowWillCloseNotification
                    object:resolved.ns_window
                     queue:nil
                usingBlock:^(NSNotification*) {
                  window_closed->store(true);
                  cancel->store(true);
                }];
    Obj<id> observer_ref(close_observer);
    auto detach_observer = [observer_ref]() {
      RunOnMainThread([observer_ref] {
        if (observer_ref.get()) {
          [[NSNotificationCenter defaultCenter] removeObserver:observer_ref.get()];
        }
      });
    };

    set_cancel_hook([cancel]() { cancel->store(true); });

    ScreenCaptureOptions sck_opts;
    sck_opts.include_cursor = options.include_cursor;
    const double logical_win_width = static_cast<double>(win_frame.size.width);
    const double fallback_scale = resolved.scale_factor;
    const Rectangle effective_content_rect = resolved.effective_content_rect;

    try {
      std::thread([target = std::move(target), lease = std::move(lease), sck_opts, win_logical_rect,
                   logical_win_width, fallback_scale, effective_content_rect,
                   window_preserves_alpha, cancel, window_closed, detach_observer,
                   finish = std::move(finish)]() mutable {
        ViewCaptureResult result;
        result.method = ViewCaptureMethod::WindowCrop;
        result.view_backend = ViewBackend::Native;
        try {
          std::string open_error;
          auto stream = target->Open(sck_opts, 30.0, *cancel, open_error);
          if (!stream) {
            if (window_closed->load()) {
              result.status = ViewCaptureStatus::WindowDestroyed;
              result.error_message = "Owning window closed during WindowCrop";
            } else if (cancel->load()) {
              result.status = ViewCaptureStatus::Cancelled;
              result.error_message = "View capture was cancelled";
            } else if (IsMacPermissionDeniedMessage(open_error) ||
                       !ScreenCapturer::HasPermission()) {
              result.status = ViewCaptureStatus::PermissionDenied;
              result.error_message =
                  open_error.empty() ? "Screen Recording permission denied" : open_error;
            } else {
              result.status = ViewCaptureStatus::Failed;
              result.error_message =
                  open_error.empty() ? "Failed to open ScreenCaptureKit window stream" : open_error;
            }
          } else {
            auto deadline = CaptureClock::now() + std::chrono::seconds(15);
            std::shared_ptr<CaptureFrame> frame;
            std::string frame_error;
            while (CaptureClock::now() < deadline && frame_error.empty() && !cancel->load() &&
                   !window_closed->load()) {
              frame = stream->NextFrame(100, frame_error);
              if (frame) break;
            }
            std::string stop_error;
            stream->Stop(stop_error);
            stream.reset();

            if (window_closed->load()) {
              result.status = ViewCaptureStatus::WindowDestroyed;
              result.error_message = "Owning window closed during WindowCrop";
            } else if (cancel->load()) {
              result.status = ViewCaptureStatus::Cancelled;
              result.error_message = "View capture was cancelled";
            } else if (!frame_error.empty()) {
              result.status = IsMacPermissionDeniedMessage(frame_error)
                                  ? ViewCaptureStatus::PermissionDenied
                                  : ViewCaptureStatus::Failed;
              result.error_message = frame_error;
            } else if (!frame) {
              result.status = ViewCaptureStatus::Failed;
              result.error_message = "Timed out waiting for window capture frame";
            } else {
              const double actual_scale =
                  logical_win_width > 0.0
                      ? static_cast<double>(frame->width) / logical_win_width
                      : fallback_scale;
              Rectangle crop_px{0, 0, 0, 0};
              if (!LogicalRectToPixelRect(win_logical_rect, actual_scale, frame->width,
                                          frame->height, crop_px)) {
                result.status = ViewCaptureStatus::EmptyRegion;
                result.error_message = "View bounds resolved to an empty crop inside window frame";
              } else {
                ScreenCaptureOptions crop_opts;
                crop_opts.crop_enabled = true;
                crop_opts.crop = crop_px;
                CaptureFrame cropped;
                if (!CropCaptureFrame(*frame, crop_opts, cropped)) {
                  result.status = ViewCaptureStatus::Failed;
                  result.error_message = "Failed to crop window frame to view bounds";
                } else {
                  auto image = CaptureFrameImage(cropped);
                  if (!image) {
                    result.status = ViewCaptureStatus::Failed;
                    result.error_message = "Failed to create image from cropped window frame";
                  } else {
                    result.status = ViewCaptureStatus::Succeeded;
                    result.image = std::move(image);
                    result.pixel_size = Size{static_cast<double>(cropped.width),
                                             static_cast<double>(cropped.height)};
                    result.scale_factor = actual_scale;
                    result.pixel_format = ViewCapturePixelFormat::Bgra8Premultiplied;
                    result.color_space = ViewCaptureColorSpace::Srgb;
                    result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
                    result.logical_bounds = effective_content_rect;
                    result.pixel_bounds = crop_px;
                    result.preserves_transparency = window_preserves_alpha;
                  }
                }
              }
            }
          }
        } catch (const std::exception& e) {
          result.status = ViewCaptureStatus::Failed;
          result.error_message = e.what();
        } catch (...) {
          result.status = ViewCaptureStatus::Failed;
          result.error_message = "Unexpected error during macOS WindowCrop";
        }
        lease.reset();
        detach_observer();
        finish(std::move(result));
      }).detach();
    } catch (...) {
      lease.reset();
      detach_observer();
      fail(ViewCaptureStatus::Failed, "Failed to start WindowCrop worker thread");
    }
  }
}
}  // namespace nativeapi::detail

namespace nativeapi {
bool ScreenCapturer::HasPermission() {
  if (@available(macOS 10.15, *)) return CGPreflightScreenCaptureAccess();
  return true;
}
bool ScreenCapturer::RequestPermission() {
  if (@available(macOS 10.15, *)) return CGRequestScreenCaptureAccess();
  return true;
}
bool ScreenCapturer::OpenPermissionSettings() {
  return [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:
      @"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"]];
}
}  // namespace nativeapi
