#import <Cocoa/Cocoa.h>

#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <thread>
#include <unordered_set>
#include "../../audio_capturer_impl.h"
#include "../../image.h"
#include "../../screen_capturer.h"
#include "audio_pcm_macos.h"
#include "capture_utils_macos.h"
#include "image_macos.h"

asm(".linker_option \"-framework\", \"ScreenCaptureKit\"");

namespace nativeapi::detail {
namespace {
std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

bool MatchesBundleIdentifier(const std::string& candidate, const std::string& target_lower) {
  if (candidate.empty() || target_lower.empty())
    return false;
  const std::string lower = ToLowerAscii(candidate);
  if (lower == target_lower)
    return true;
  // Match Chromium/Electron helper bundles such as "<bundle_id>.helper*".
  return lower.size() > target_lower.size() &&
         lower.compare(0, target_lower.size(), target_lower) == 0 &&
         lower[target_lower.size()] == '.';
}

int PickScreenCaptureSampleRate(int requested_rate) {
  switch (requested_rate) {
    case 8000:
    case 16000:
    case 24000:
    case 48000:
      return requested_rate;
    default:
      return 48000;
  }
}
}  // namespace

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
        result.push_back(
            {static_cast<uint32_t>(app.processIdentifier), ToStdString(app.bundleIdentifier),
             ToStdString(app.localizedName), icon ? CreateImageFromCGImage(icon, "PNG") : nullptr,
             app.processIdentifier == front});
      }
    }
  }
  return result;
}

struct AudioOutput {
  std::shared_ptr<AudioSession> session;
  int target_sample_rate = 48000;
  int target_channels = 2;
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
            nativeapi::detail::ConvertAudioPCM(*format, *list, frames, pcm,
                                               output->target_sample_rate,
                                               output->target_channels);
  if (block)
    CFRelease(block);
  if (ok)
    output->session->Samples(pcm.data(), pcm.size() * sizeof(int16_t));
  else
    output->Fail("Unsupported ScreenCaptureKit audio format");
}
@end

namespace nativeapi::detail {
std::string StreamAudio(const std::shared_ptr<AudioSession>& session,
                        const AudioStreamConfig& stream_config) {
  if (@available(macOS 13.0, *)) {
    @autoreleasepool {
      const uint32_t pid = stream_config.pid;
      const std::string target_bundle_lower = ToLowerAscii(stream_config.application_identifier);
      const bool by_bundle = !target_bundle_lower.empty();

      NSRunningApplication* target =
          pid ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid] : nil;
      if (pid && !target)
        return "Application exited";

      std::vector<std::string> matched_bundle_paths;
      NSMutableArray<NSRunningApplication*>* matched_running_apps = [NSMutableArray array];
      if (by_bundle) {
        for (NSRunningApplication* running in NSWorkspace.sharedWorkspace.runningApplications) {
          if (running.terminated || running.processIdentifier <= 0)
            continue;
          const std::string bid = ToStdString(running.bundleIdentifier);
          if (MatchesBundleIdentifier(bid, target_bundle_lower)) {
            [matched_running_apps addObject:running];
            if (ToLowerAscii(bid) == target_bundle_lower && running.bundleURL.path) {
              std::string path = ToStdString(running.bundleURL.path);
              if (!path.empty()) {
                if (path.back() != '/')
                  path.push_back('/');
                matched_bundle_paths.push_back(std::move(path));
              }
            }
          }
        }
        // Also include helper apps nested inside the matched .app bundle directory.
        if (!matched_bundle_paths.empty()) {
          std::unordered_set<pid_t> seen_pids;
          for (NSRunningApplication* existing in matched_running_apps)
            seen_pids.insert(existing.processIdentifier);
          for (NSRunningApplication* running in NSWorkspace.sharedWorkspace.runningApplications) {
            if (running.terminated || running.processIdentifier <= 0 ||
                seen_pids.count(running.processIdentifier) || !running.bundleURL.path)
              continue;
            const std::string path = ToStdString(running.bundleURL.path);
            for (const auto& root : matched_bundle_paths) {
              if (path.size() >= root.size() && path.compare(0, root.size(), root) == 0) {
                [matched_running_apps addObject:running];
                seen_pids.insert(running.processIdentifier);
                break;
              }
            }
          }
        }
      }

      auto sources = std::make_shared<ContentCompletion>();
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
      if (by_bundle) {
        std::unordered_set<pid_t> matched_pids;
        for (NSRunningApplication* running in matched_running_apps)
          matched_pids.insert(running.processIdentifier);

        NSMutableArray<SCRunningApplication*>* included = [NSMutableArray array];
        for (SCRunningApplication* app in sources->content.get().applications) {
          const std::string bid = ToStdString(app.bundleIdentifier);
          if (MatchesBundleIdentifier(bid, target_bundle_lower) ||
              matched_pids.count(app.processID)) {
            [included addObject:app];
            if (!matched_pids.count(app.processID)) {
              if (NSRunningApplication* running =
                      [NSRunningApplication runningApplicationWithProcessIdentifier:app.processID]) {
                [matched_running_apps addObject:running];
                matched_pids.insert(app.processID);
              }
            }
          }
        }
        if ([included count] == 0)
          return "Application unavailable for capture";
        filter = Autorelease([[SCContentFilter alloc] initWithDisplay:display
                                                includingApplications:included
                                                     exceptingWindows:@[]]);
      } else if (pid) {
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
      config.excludesCurrentProcessAudio = stream_config.exclude_own_audio;
      config.sampleRate = PickScreenCaptureSampleRate(stream_config.sample_rate);
      config.channelCount = stream_config.channel_count;
      config.width = config.height = 2;
      config.minimumFrameInterval = CMTimeMake(1, 1);
      auto receiver = Autorelease([[NativeAPIAudioOutput alloc] init]);
      auto output = std::make_shared<AudioOutput>();
      output->session = session;
      output->target_sample_rate = stream_config.sample_rate;
      output->target_channels = stream_config.channel_count;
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
            if (target && target.terminated) {
              error = "Application exited";
              break;
            }
            if (by_bundle && [matched_running_apps count] > 0) {
              bool any_alive = false;
              for (NSRunningApplication* running in matched_running_apps) {
                if (!running.terminated) {
                  any_alive = true;
                  break;
                }
              }
              if (!any_alive) {
                error = "Application exited";
                break;
              }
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
