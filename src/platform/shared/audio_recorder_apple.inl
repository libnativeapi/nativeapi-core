#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>
#import <TargetConditionals.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>

#include "../../audio_recorder_impl.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

template <typename T>
T RetainObj(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void ReleaseObj(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

template <typename T>
T AutoreleaseObj(T value) {
#if !__has_feature(objc_arc)
  return [value autorelease];
#else
  return value;
#endif
}

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

NSString* StdToNSString(const std::string& str) {
  return [NSString stringWithUTF8String:str.c_str()];
}

#if TARGET_OS_IPHONE
void EnsureIosRecordAudioSession() {
  @autoreleasepool {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    AVAudioSessionCategory current = session.category;
    if (![current isEqualToString:AVAudioSessionCategoryRecord] &&
        ![current isEqualToString:AVAudioSessionCategoryPlayAndRecord]) {
      NSError* error = nil;
      [session setCategory:AVAudioSessionCategoryPlayAndRecord
                      mode:AVAudioSessionModeDefault
                   options:AVAudioSessionCategoryOptionDefaultToSpeaker
                     error:&error];
      if (error) {
        NATIVEAPI_LOG_WARN("AudioRecorder",
                           "AVAudioSession setCategory warning: "
                               << NSStringToStd(error.localizedDescription));
      }
    }
    NSError* act_error = nil;
    [session setActive:YES error:&act_error];
    if (act_error) {
      NATIVEAPI_LOG_WARN("AudioRecorder",
                         "AVAudioSession setActive warning: "
                             << NSStringToStd(act_error.localizedDescription));
    }
  }
}
#endif

struct AppleRecorderDelegateBridge {
  std::function<void(std::string)> on_failed;
  std::atomic<bool> active{true};
};

}  // namespace
}  // namespace nativeapi

@interface NativeAPIAudioRecorderDelegate : NSObject <AVAudioRecorderDelegate> {
 @public
  std::shared_ptr<nativeapi::AppleRecorderDelegateBridge> bridge;
}
@end

@implementation NativeAPIAudioRecorderDelegate

- (void)audioRecorderEncodeErrorDidOccur:(AVAudioRecorder*)recorder error:(NSError*)error {
  (void)recorder;
  if (!bridge || !bridge->active.load(std::memory_order_acquire) || !bridge->on_failed) {
    return;
  }
  std::string msg =
      error && error.localizedDescription
          ? nativeapi::NSStringToStd(error.localizedDescription)
          : "AVAudioRecorder encode error";
  bridge->on_failed(std::move(msg));
}

- (void)audioRecorderDidFinishRecording:(AVAudioRecorder*)recorder successfully:(BOOL)flag {
  (void)recorder;
  if (!flag && bridge && bridge->active.load(std::memory_order_acquire) && bridge->on_failed) {
    bridge->on_failed("AVAudioRecorder finished unsuccessfully");
  }
}

@end

namespace nativeapi {

struct AudioRecorder::Impl::Platform {
  enum class Mode { None, File, Stream };

  Mode mode = Mode::None;
  std::string output_path;

  // File recording (AVAudioRecorder) state.
  std::mutex file_mutex;
  AVAudioRecorder* av_recorder = nil;
  NativeAPIAudioRecorderDelegate* av_delegate = nil;
  std::shared_ptr<AppleRecorderDelegateBridge> delegate_bridge;
  dispatch_queue_t meter_queue = nullptr;
  dispatch_source_t meter_timer = nullptr;
  std::atomic<bool> file_paused{false};
  double cached_file_duration = 0.0;

  // Stream recording (AVAudioEngine + AVAudioConverter + lock-free SPSC ring buffer) state.
  AVAudioEngine* audio_engine = nil;
  AVAudioConverter* audio_converter = nil;
  AVAudioPCMBuffer* converted_buffer = nil;
  bool tap_installed = false;
  std::shared_ptr<audio_recorder_internal::PcmConsumerSession> pcm_session;

  void StopMeterTimerLocked() {
    if (meter_timer) {
      dispatch_source_cancel(meter_timer);
#if !__has_feature(objc_arc)
      dispatch_release(meter_timer);
#endif
      meter_timer = nullptr;
    }
  }

  void ReleaseMeterQueue() {
    if (meter_queue) {
      // Drain any in-flight timer callback synchronously so no callback touches av_recorder after
      // we stop/release it.
      dispatch_sync(meter_queue, ^{
      });
#if !__has_feature(objc_arc)
      dispatch_release(meter_queue);
#endif
      meter_queue = nullptr;
    }
  }

  void CleanupFileRecorder(bool delete_file) {
    {
      std::lock_guard<std::mutex> lock(file_mutex);
      StopMeterTimerLocked();
      if (delegate_bridge) {
        delegate_bridge->active.store(false, std::memory_order_release);
      }
    }
    ReleaseMeterQueue();

    AVAudioRecorder* rec = nil;
    NativeAPIAudioRecorderDelegate* del = nil;
    std::string path;
    {
      std::lock_guard<std::mutex> lock(file_mutex);
      rec = av_recorder;
      del = av_delegate;
      av_recorder = nil;
      av_delegate = nil;
      delegate_bridge.reset();
      path = output_path;
      file_paused.store(false, std::memory_order_release);
    }

    @autoreleasepool {
      if (rec) {
        rec.delegate = nil;
        if (rec.isRecording) {
          cached_file_duration = rec.currentTime;
        }
        [rec stop];
        if (delete_file) {
          [rec deleteRecording];
        }
        ReleaseObj(rec);
      }
      if (del) {
        ReleaseObj(del);
      }
    }

    if (delete_file && !path.empty()) {
      audio_recorder_dsp::RemoveUtf8File(path);
    }
  }

  void CleanupStreamEngine(bool cancel) {
    if (pcm_session) {
      pcm_session->SetPaused(true);
    }
    @autoreleasepool {
      if (audio_engine) {
        if (tap_installed) {
          [audio_engine.inputNode removeTapOnBus:0];
          tap_installed = false;
        }
        [audio_engine stop];
        ReleaseObj(audio_engine);
        audio_engine = nil;
      }
      if (audio_converter) {
        ReleaseObj(audio_converter);
        audio_converter = nil;
      }
      if (converted_buffer) {
        ReleaseObj(converted_buffer);
        converted_buffer = nil;
      }
    }
    if (pcm_session) {
      pcm_session->StopAndJoin(cancel);
    }
  }
};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return true;
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat format) {
  switch (format) {
    case AudioRecordFormat::AacM4a:
    case AudioRecordFormat::WavPcm16:
      return true;
    case AudioRecordFormat::OpusOgg:
      return false;
  }
  return false;
}

void AudioRecorder::Impl::PlatformInit() {
  platform = new Platform();
}

void AudioRecorder::Impl::PlatformDestroy() {
  if (!platform) {
    return;
  }
  if (platform->mode == Platform::Mode::File) {
    platform->CleanupFileRecorder(true);
  } else if (platform->mode == Platform::Mode::Stream) {
    platform->CleanupStreamEngine(true);
  }
  platform->pcm_session.reset();
  platform->mode = Platform::Mode::None;
  delete platform;
  platform = nullptr;
}

bool AudioRecorder::Impl::PlatformStartToFile(const AudioFileRecordOptions& options) {
  @autoreleasepool {
#if TARGET_OS_IPHONE
    EnsureIosRecordAudioSession();
#endif
    NSString* ns_path = StdToNSString(options.output_path);
    if (!ns_path || ns_path.length == 0) {
      return false;
    }

    NSString* parent_dir = [ns_path stringByDeletingLastPathComponent];
    if (parent_dir && parent_dir.length > 0) {
      NSError* dir_error = nil;
      [[NSFileManager defaultManager] createDirectoryAtPath:parent_dir
                                withIntermediateDirectories:YES
                                                 attributes:nil
                                                      error:&dir_error];
    }

    NSURL* url = [NSURL fileURLWithPath:ns_path];
    if (!url) {
      return false;
    }

    NSDictionary<NSString*, id>* settings = nil;
    if (options.format == AudioRecordFormat::AacM4a) {
      settings = @{
        AVFormatIDKey : @(kAudioFormatMPEG4AAC),
        AVSampleRateKey : @(options.sample_rate),
        AVNumberOfChannelsKey : @(options.channels),
        AVEncoderBitRateKey : @(options.bit_rate),
        AVEncoderAudioQualityKey : @(AVAudioQualityHigh),
      };
    } else if (options.format == AudioRecordFormat::WavPcm16) {
      settings = @{
        AVFormatIDKey : @(kAudioFormatLinearPCM),
        AVSampleRateKey : @(options.sample_rate),
        AVNumberOfChannelsKey : @(options.channels),
        AVLinearPCMBitDepthKey : @16,
        AVLinearPCMIsBigEndianKey : @NO,
        AVLinearPCMIsFloatKey : @NO,
        AVLinearPCMIsNonInterleaved : @NO,
      };
    } else {
      return false;
    }

    NSError* error = nil;
    AVAudioRecorder* recorder = [[AVAudioRecorder alloc] initWithURL:url
                                                            settings:settings
                                                               error:&error];
    if (!recorder || error) {
      NATIVEAPI_LOG_ERROR("AudioRecorder",
                          "AVAudioRecorder init failed: "
                              << NSStringToStd(error ? error.localizedDescription : nil));
      if (recorder) {
        ReleaseObj(recorder);
      }
      return false;
    }

    NativeAPIAudioRecorderDelegate* delegate = [[NativeAPIAudioRecorderDelegate alloc] init];
    auto bridge = std::make_shared<AppleRecorderDelegateBridge>();
    bridge->on_failed = [this](std::string msg) { EmitFailed(std::move(msg)); };
    delegate->bridge = bridge;
    recorder.delegate = delegate;
    recorder.meteringEnabled = (options.meter_interval_ms > 0) ? YES : NO;

    if (![recorder prepareToRecord] || ![recorder record]) {
      NATIVEAPI_LOG_ERROR("AudioRecorder", "AVAudioRecorder prepareToRecord/record failed");
      recorder.delegate = nil;
      [recorder deleteRecording];
      ReleaseObj(recorder);
      ReleaseObj(delegate);
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(platform->file_mutex);
      platform->av_recorder = recorder;
      platform->av_delegate = delegate;
      platform->delegate_bridge = bridge;
      platform->output_path = options.output_path;
      platform->cached_file_duration = 0.0;
      platform->file_paused.store(false, std::memory_order_release);
      platform->mode = Platform::Mode::File;
    }

    if (options.meter_interval_ms > 0) {
      const uint64_t interval_ns =
          static_cast<uint64_t>(std::max(options.meter_interval_ms, 15)) * NSEC_PER_MSEC;
      dispatch_queue_t queue =
          dispatch_queue_create("org.libnativeapi.audio_recorder.meter", DISPATCH_QUEUE_SERIAL);
      dispatch_source_t timer =
          dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
      dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, interval_ns), interval_ns,
                                5 * NSEC_PER_MSEC);

      Platform* plat = platform;
      AudioRecorder::Impl* self = this;
      dispatch_source_set_event_handler(timer, ^{
        @autoreleasepool {
          if (plat->file_paused.load(std::memory_order_acquire)) {
            return;
          }
          double peak_db = audio_recorder_dsp::kMinDecibels;
          double avg_db = audio_recorder_dsp::kMinDecibels;
          bool valid = false;
          {
            std::lock_guard<std::mutex> lock(plat->file_mutex);
            if (plat->av_recorder && plat->av_recorder.isRecording) {
              [plat->av_recorder updateMeters];
              peak_db = static_cast<double>([plat->av_recorder peakPowerForChannel:0]);
              avg_db = static_cast<double>([plat->av_recorder averagePowerForChannel:0]);
              plat->cached_file_duration = plat->av_recorder.currentTime;
              valid = true;
            }
          }
          if (valid) {
            self->EmitMeter(peak_db, avg_db);
          }
        }
      });

      {
        std::lock_guard<std::mutex> lock(platform->file_mutex);
        platform->meter_queue = queue;
        platform->meter_timer = timer;
      }
      dispatch_resume(timer);
    }

    return true;
  }
}

bool AudioRecorder::Impl::PlatformStartStream(const AudioStreamRecordOptions& options) {
  @autoreleasepool {
#if TARGET_OS_IPHONE
    EnsureIosRecordAudioSession();
#endif
    AVAudioEngine* engine = [[AVAudioEngine alloc] init];
    if (!engine) {
      return false;
    }

    AVAudioInputNode* input_node = engine.inputNode;
    if (!input_node) {
      ReleaseObj(engine);
      return false;
    }

    AVAudioFormat* input_format = [input_node outputFormatForBus:0];
    if (!input_format || input_format.sampleRate <= 0.0 || input_format.channelCount == 0) {
      NATIVEAPI_LOG_ERROR("AudioRecorder", "No valid audio input format available");
      ReleaseObj(engine);
      return false;
    }

    AVAudioFormat* target_format =
        AutoreleaseObj([[AVAudioFormat alloc]
            initWithCommonFormat:AVAudioPCMFormatInt16
                      sampleRate:static_cast<double>(options.sample_rate)
                        channels:static_cast<AVAudioChannelCount>(options.channels)
                     interleaved:YES]);
    if (!target_format) {
      ReleaseObj(engine);
      return false;
    }

    AVAudioConverter* converter = [[AVAudioConverter alloc] initFromFormat:input_format
                                                                  toFormat:target_format];
    if (!converter) {
      NATIVEAPI_LOG_ERROR("AudioRecorder", "AVAudioConverter creation failed");
      ReleaseObj(engine);
      return false;
    }

    // Pre-allocate the conversion output buffer ONCE before starting capture so the real-time
    // audio tap never allocates memory on the OS audio callback thread.
    const double ratio =
        static_cast<double>(options.sample_rate) / std::max(input_format.sampleRate, 1.0);
    const AVAudioFrameCount tap_buffer_frames = static_cast<AVAudioFrameCount>(
        std::clamp<int>(static_cast<int>(input_format.sampleRate * options.frame_duration_ms / 1000.0),
                        256, 8192));
    const AVAudioFrameCount out_capacity = static_cast<AVAudioFrameCount>(
        std::max<size_t>(16384u, static_cast<size_t>(std::ceil(tap_buffer_frames * ratio * 4.0))));
    AVAudioPCMBuffer* out_buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:target_format
                                                                 frameCapacity:out_capacity];
    if (!out_buffer || !out_buffer.int16ChannelData || !out_buffer.int16ChannelData[0]) {
      if (out_buffer) {
        ReleaseObj(out_buffer);
      }
      ReleaseObj(converter);
      ReleaseObj(engine);
      return false;
    }

    auto session = std::make_shared<audio_recorder_internal::PcmConsumerSession>();
    audio_recorder_internal::PcmConsumerSession::Config cfg;
    cfg.sample_rate = options.sample_rate;
    cfg.channels = options.channels;
    cfg.frame_duration_ms = options.frame_duration_ms;
    cfg.meter_interval_ms = options.meter_interval_ms;
    cfg.stream_samples = true;

    audio_recorder_internal::PcmConsumerSession::Callbacks cbs;
    cbs.on_samples = [this](std::string pcm_b64, int sr, int ch, int frames) {
      EmitSamples(std::move(pcm_b64), sr, ch, frames);
    };
    cbs.on_meter = [this](double peak_db, double rms_db) { EmitMeter(peak_db, rms_db); };
    cbs.on_error = [this](std::string msg) { EmitFailed(std::move(msg)); };

    if (!session->Start(cfg, std::move(cbs))) {
      ReleaseObj(out_buffer);
      ReleaseObj(converter);
      ReleaseObj(engine);
      return false;
    }

    const int target_channels = options.channels;
    // Install real-time tap. Inside the block: ZERO mutexes, ZERO EmitAsync, ZERO file I/O,
    // ZERO buffer allocations — writes converted S16LE straight into the pre-allocated SPSC ring.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [input_node
        installTapOnBus:0
             bufferSize:tap_buffer_frames
                 format:input_format
                  block:^(AVAudioPCMBuffer* buffer, AVAudioTime* when) {
                    (void)when;
                    if (!buffer || buffer.frameLength == 0 || !session->IsCapturingRealtime()) {
                      return;
                    }
                    out_buffer.frameLength = out_capacity;
                    __block BOOL supplied = NO;
                    NSError* conv_err = nil;
                    AVAudioConverterOutputStatus status = [converter
                        convertToBuffer:out_buffer
                                  error:&conv_err
                        withInputFromBlock:^AVAudioBuffer*(AVAudioPacketCount inNumberOfPackets,
                                                           AVAudioConverterInputStatus* outStatus) {
                          (void)inNumberOfPackets;
                          if (supplied) {
                            *outStatus = AVAudioConverterInputStatus_NoDataNow;
                            return nil;
                          }
                          supplied = YES;
                          *outStatus = AVAudioConverterInputStatus_HaveData;
                          return buffer;
                        }];
                    if ((status == AVAudioConverterOutputStatus_HaveData ||
                         status == AVAudioConverterOutputStatus_InputRanDry) &&
                        out_buffer.frameLength > 0 && out_buffer.int16ChannelData &&
                        out_buffer.int16ChannelData[0]) {
                      const size_t sample_count =
                          static_cast<size_t>(out_buffer.frameLength) *
                          static_cast<size_t>(target_channels);
                      session->ring_buffer.Push(out_buffer.int16ChannelData[0], sample_count);
                    }
                  }];
#pragma clang diagnostic pop

    [engine prepare];
    NSError* start_error = nil;
    if (![engine startAndReturnError:&start_error]) {
      NATIVEAPI_LOG_ERROR("AudioRecorder",
                          "AVAudioEngine start failed: "
                              << NSStringToStd(start_error ? start_error.localizedDescription : nil));
      [input_node removeTapOnBus:0];
      [engine stop];
      session->StopAndJoin(true);
      ReleaseObj(out_buffer);
      ReleaseObj(converter);
      ReleaseObj(engine);
      return false;
    }

    platform->audio_engine = engine;
    platform->audio_converter = converter;
    platform->converted_buffer = out_buffer;
    platform->tap_installed = true;
    platform->pcm_session = std::move(session);
    platform->output_path.clear();
    platform->mode = Platform::Mode::Stream;
    return true;
  }
}

bool AudioRecorder::Impl::PlatformPause() {
  if (platform->mode == Platform::Mode::File) {
    @autoreleasepool {
      std::lock_guard<std::mutex> lock(platform->file_mutex);
      if (!platform->av_recorder) {
        return false;
      }
      platform->cached_file_duration = platform->av_recorder.currentTime;
      [platform->av_recorder pause];
      platform->file_paused.store(true, std::memory_order_release);
      return true;
    }
  }
  if (platform->mode == Platform::Mode::Stream) {
    @autoreleasepool {
      if (!platform->audio_engine || !platform->pcm_session) {
        return false;
      }
      platform->pcm_session->SetPaused(true);
      [platform->audio_engine pause];
      return true;
    }
  }
  return false;
}

bool AudioRecorder::Impl::PlatformResume() {
  if (platform->mode == Platform::Mode::File) {
    @autoreleasepool {
      std::lock_guard<std::mutex> lock(platform->file_mutex);
      if (!platform->av_recorder) {
        return false;
      }
      if (![platform->av_recorder record]) {
        return false;
      }
      platform->file_paused.store(false, std::memory_order_release);
      return true;
    }
  }
  if (platform->mode == Platform::Mode::Stream) {
    @autoreleasepool {
      if (!platform->audio_engine || !platform->pcm_session) {
        return false;
      }
      if (platform->audio_converter) {
        [platform->audio_converter reset];
      }
      NSError* err = nil;
      if (![platform->audio_engine startAndReturnError:&err]) {
        return false;
      }
      platform->pcm_session->SetPaused(false);
      return true;
    }
  }
  return false;
}

bool AudioRecorder::Impl::PlatformStop(std::string& out_file_path,
                                       double& out_duration,
                                       std::string& out_error) {
  if (platform->mode == Platform::Mode::File) {
    out_file_path = platform->output_path;
    {
      std::lock_guard<std::mutex> lock(platform->file_mutex);
      if (platform->av_recorder && platform->av_recorder.currentTime > 0.0) {
        platform->cached_file_duration = platform->av_recorder.currentTime;
      }
    }
    platform->CleanupFileRecorder(false);
    out_duration = platform->cached_file_duration;
    platform->output_path.clear();
    platform->mode = Platform::Mode::None;
    return true;
  }
  if (platform->mode == Platform::Mode::Stream) {
    out_file_path.clear();
    platform->CleanupStreamEngine(false);
    const bool ok = !platform->pcm_session || !platform->pcm_session->HasFailed();
    out_duration = platform->pcm_session ? platform->pcm_session->GetDurationSeconds() : 0.0;
    if (!ok && platform->pcm_session) {
      out_error = platform->pcm_session->GetErrorMessage();
    }
    platform->pcm_session.reset();
    platform->mode = Platform::Mode::None;
    return ok;
  }
  return false;
}

bool AudioRecorder::Impl::PlatformCancel() {
  if (platform->mode == Platform::Mode::File) {
    platform->CleanupFileRecorder(true);
    platform->output_path.clear();
    platform->cached_file_duration = 0.0;
    platform->mode = Platform::Mode::None;
    return true;
  }
  if (platform->mode == Platform::Mode::Stream) {
    platform->CleanupStreamEngine(true);
    platform->pcm_session.reset();
    platform->mode = Platform::Mode::None;
    return true;
  }
  return false;
}

double AudioRecorder::Impl::PlatformGetDuration() const {
  if (!platform) {
    return 0.0;
  }
  if (platform->mode == Platform::Mode::File) {
    @autoreleasepool {
      std::lock_guard<std::mutex> lock(platform->file_mutex);
      if (platform->av_recorder && platform->av_recorder.isRecording) {
        return platform->av_recorder.currentTime;
      }
      return platform->cached_file_duration;
    }
  }
  if (platform->mode == Platform::Mode::Stream && platform->pcm_session) {
    return platform->pcm_session->GetDurationSeconds();
  }
  return 0.0;
}

}  // namespace nativeapi
