#import <Cocoa/Cocoa.h>

#include <unistd.h>
#include <thread>
#include "../../audio_capturer_impl.h"
#include "../../image.h"
#include "../../screen_capturer.h"
#include "audio_pcm_macos.h"
#include "capture_utils_macos.h"

asm(".linker_option \"-framework\", \"ScreenCaptureKit\"");

namespace nativeapi::detail {
AudioCapabilities AudioBackend() {
  if (@available(macOS 13.0, *)) {
    return {true, true, true, static_cast<uint32_t>(getpid()), ScreenCapturer::HasPermission()};
  }
  return {};
}

std::vector<AudioApplication> AudioApplications() {
  std::vector<AudioApplication> result;
  @autoreleasepool {
    auto workspace = NSWorkspace.sharedWorkspace;
    auto front = workspace.frontmostApplication.processIdentifier;
    for (NSRunningApplication* app in workspace.runningApplications) {
      if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.terminated ||
          app.processIdentifier <= 0)
        continue;
      @autoreleasepool {
        NSRect bounds = NSMakeRect(0, 0, 64, 64);
        auto icon = [app.icon CGImageForProposedRect:&bounds context:nil hints:nil];
        auto bitmap = icon ? Autorelease([[NSBitmapImageRep alloc] initWithCGImage:icon]) : nil;
        NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        result.push_back(
            {static_cast<uint32_t>(app.processIdentifier), ToStdString(app.bundleIdentifier),
             ToStdString(app.localizedName),
             png ? Image::FromBase64(ToStdString([png base64EncodedStringWithOptions:0])) : nullptr,
             app.processIdentifier == front});
      }
    }
  }
  return result;
}

struct AudioOutput {
  std::shared_ptr<AudioSession> session;
  std::mutex mutex;
  std::string failure;
  void Fail(std::string message) {
    std::lock_guard<std::mutex> lock(mutex);
    if (failure.empty())
      failure = message.empty() ? "ScreenCaptureKit stopped" : std::move(message);
  }
};
}  // namespace nativeapi::detail

API_AVAILABLE(macos(13.0))
@interface NativeAPIAudioOutput : NSObject <SCStreamOutput, SCStreamDelegate> {
 @public
  std::shared_ptr<nativeapi::detail::AudioOutput> output;
}
@end

@implementation NativeAPIAudioOutput
- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error {
  output->Fail(nativeapi::ToStdString(error.localizedDescription));
}

- (void)stream:(SCStream*)stream
    didOutputSampleBuffer:(CMSampleBufferRef)sample
                   ofType:(SCStreamOutputType)type {
  if (type != SCStreamOutputTypeAudio || !CMSampleBufferDataIsReady(sample) ||
      output->session->state != nativeapi::detail::AudioState::Active)
    return;
  auto frames = CMSampleBufferGetNumSamples(sample);
  if (frames <= 0)
    return;
  auto description = CMSampleBufferGetFormatDescription(sample);
  auto format =
      description ? CMAudioFormatDescriptionGetStreamBasicDescription(description) : nullptr;
  alignas(AudioBufferList) unsigned char storage[sizeof(AudioBufferList) + sizeof(AudioBuffer)]{};
  auto* list = reinterpret_cast<AudioBufferList*>(storage);
  CMBlockBufferRef block = nullptr;
  std::vector<int16_t> pcm;
  bool ok = format &&
            CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
                sample, nullptr, list, sizeof(storage), nullptr, nullptr, 0, &block) == noErr &&
            nativeapi::detail::ConvertAudioPCM(*format, *list, frames, pcm);
  if (block)
    CFRelease(block);
  if (ok)
    output->session->Samples(pcm.data(), pcm.size() * sizeof(int16_t));
  else
    output->Fail("Unsupported ScreenCaptureKit audio format");
}
@end

namespace nativeapi::detail {
std::string StreamAudio(const std::shared_ptr<AudioSession>& session, uint32_t pid, bool exclude) {
  if (@available(macOS 13.0, *)) {
    @autoreleasepool {
      NSRunningApplication* target =
          pid ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid] : nil;
      if (pid && !target)
        return "Application exited";
      auto sources = std::make_shared<Completion>();
      [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                                 onScreenWindowsOnly:NO
                                                   completionHandler:^(SCShareableContent* content,
                                                                       NSError* error) {
                                                     sources->content =
                                                         Obj<SCShareableContent*>(content);
                                                     sources->Complete(error);
                                                   }];
      auto cancelled = [&] { return session->Finished(); };
      std::string error;
      if (!sources->WaitUntil(cancelled, error))
        return error;
      SCDisplay* display = sources->content.get().displays.firstObject;
      if (!display)
        return "No display available for audio capture";
      SCContentFilter* filter = nil;
      if (pid) {
        for (SCRunningApplication* app in sources->content.get().applications) {
          if (app.processID == static_cast<pid_t>(pid)) {
            filter = Autorelease([[SCContentFilter alloc] initWithDisplay:display
                                                    includingApplications:@[ app ]
                                                         exceptingWindows:@[]]);
            break;
          }
        }
        if (!filter)
          return "Application unavailable for capture";
      } else {
        filter = Autorelease([[SCContentFilter alloc] initWithDisplay:display
                                                     excludingWindows:@[]]);
      }
      auto config = Autorelease([[SCStreamConfiguration alloc] init]);
      config.capturesAudio = YES;
      config.excludesCurrentProcessAudio = exclude;
      config.sampleRate = 48000;
      config.channelCount = 2;
      config.width = config.height = 2;
      config.minimumFrameInterval = CMTimeMake(1, 1);
      auto receiver = Autorelease([[NativeAPIAudioOutput alloc] init]);
      auto output = std::make_shared<AudioOutput>();
      output->session = session;
      receiver->output = output;
      auto stream = Autorelease([[SCStream alloc] initWithFilter:filter
                                                   configuration:config
                                                        delegate:receiver]);
      NSError* failure = nil;
      auto queue = dispatch_queue_create("org.libnativeapi.audio", DISPATCH_QUEUE_SERIAL);
      bool added = [stream addStreamOutput:receiver
                                      type:SCStreamOutputTypeAudio
                        sampleHandlerQueue:queue
                                     error:&failure];
#if !__has_feature(objc_arc)
      dispatch_release(queue);
#endif
      if (!added)
        return ToStdString(failure.localizedDescription);
      auto start = std::make_shared<Completion>();
      [stream startCaptureWithCompletionHandler:^(NSError* err) {
        start->Complete(err);
      }];
      if (start->WaitUntil(cancelled, error)) {
        while (!session->Finished()) {
          {
            std::lock_guard<std::mutex> lock(output->mutex);
            if (!output->failure.empty()) {
              error = output->failure;
              break;
            }
          }
          @autoreleasepool {
            if (target.terminated) {
              error = "Application exited";
              break;
            }
            if (!ScreenCapturer::HasPermission()) {
              error = "Capture permission revoked";
              break;
            }
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
      }
      auto stop = std::make_shared<Completion>();
      [stream stopCaptureWithCompletionHandler:^(NSError* err) {
        stop->Complete(err);
      }];
      std::string ignored;
      stop->WaitUntil([] { return false; }, ignored);
      [stream removeStreamOutput:receiver type:SCStreamOutputTypeAudio error:nullptr];
      return error;
    }
  }
  return "Audio capture requires macOS 13";
}
}  // namespace nativeapi::detail
