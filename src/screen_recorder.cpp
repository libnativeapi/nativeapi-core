#include "screen_recorder.h"
#include "foundation/log.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include "foundation/dispatcher.h"
#include "screen_capture_backend.h"

namespace nativeapi {
namespace {
using detail::CaptureClock;
struct RecordingSession {
  std::mutex mutex;
  ScreenRecordingState state = ScreenRecordingState::Idle;
  std::atomic<bool> cancel{false};
  std::atomic<bool> stop{false};
  bool destroyed = false;
  double duration = 0;
  std::string path;
  CaptureClock::time_point stopped_at;
  std::function<void(ScreenRecordingState, std::string)> notify;
};

void Notify(const std::shared_ptr<RecordingSession>& session, ScreenRecordingState state,
            const std::string& message = {}) {
  auto notify = session->notify;
  if (!RunOnMainThread([notify, state, message] { notify(state, message); })) {
    if (!IsMainThreadDispatchSupported()) {
      notify(state, message);
    } else {
      NATIVEAPI_LOG_WARN("ScreenRecorder",
                         "Failed to dispatch recording state notification to main thread");
    }
  }
}

void Record(const std::shared_ptr<RecordingSession>& session,
            std::shared_ptr<detail::CaptureLease> lease, ScreenRecordingOptions options) {
  detail::CaptureOutputFile output;
  std::unique_ptr<detail::CaptureStream> stream;
  std::unique_ptr<detail::CaptureEncoder> encoder;
  std::string error;
  bool have_frame = false;
  CaptureClock::time_point first_time;
  double last_time = -1;
  int width = 0, height = 0;
  auto finish_state = ScreenRecordingState::Failed;
  std::string output_path;
  {
    std::lock_guard<std::mutex> lock(session->mutex);
    output_path = session->path;
  }
  try {
    if (!session->cancel && output.Create(output_path, error))
      stream = lease->target->Open(options.capture, options.frame_rate, session->cancel, error);
    if (!stream && error.empty() && !session->cancel) error = "Cannot open the capture stream";
    auto deadline = CaptureClock::now() + std::chrono::seconds(15);
    detail::CaptureFrame cropped, fitted;
    while (stream && error.empty() && !session->cancel && !session->stop) {
      auto frame = stream->NextFrame(100, error);
      if (!frame) {
        if (!have_frame && CaptureClock::now() >= deadline) error = "Timed out waiting for the first frame";
        continue;
      }
      double seconds = have_frame ? std::chrono::duration<double>(frame->time - first_time).count() : 0;
      if (have_frame && seconds < last_time + 1.0 / options.frame_rate) continue;
      const detail::CaptureFrame* cropped_frame = nullptr;
      if (!options.capture.crop_enabled) {
        if (frame->width <= 0 || frame->height <= 0 ||
            frame->pixels.size() != size_t(frame->width) * size_t(frame->height) * 4) {
          error = "Capture crop is outside the current source image"; break;
        }
        cropped_frame = frame.get();
      } else {
        if (!detail::CropCaptureFrame(*frame, options.capture, cropped)) {
          error = "Capture crop is outside the current source image"; break;
        }
        cropped_frame = &cropped;
      }
      if (!encoder) {
        width = (cropped_frame->width + 1) & ~1;
        height = (cropped_frame->height + 1) & ~1;
        encoder = detail::CreateCaptureEncoder(output.TemporaryPath(), width, height, options, error);
        if (!encoder) { if (error.empty()) error = "Cannot create an H.264 encoder"; break; }
      }
      const detail::CaptureFrame* encode_frame = cropped_frame;
      if (cropped_frame->width != width || cropped_frame->height != height) {
        if (!detail::FitCaptureFrame(*cropped_frame, width, height, fitted)) {
          if (error.empty()) error = "Cannot encode a video frame";
          break;
        }
        encode_frame = &fitted;
      }
      if (!encoder->Append(*encode_frame, seconds, error)) {
        if (error.empty()) error = "Cannot encode a video frame";
        break;
      }
      bool started = false;
      {
        std::lock_guard<std::mutex> lock(session->mutex);
        if (session->cancel) break;
        if (!have_frame) {
          first_time = frame->time;
          session->state = ScreenRecordingState::Recording;
          started = true;
        }
        have_frame = true;
        last_time = seconds;
        session->duration = seconds;
      }
      if (started) Notify(session, ScreenRecordingState::Recording);
    }
    if (stream) {
      std::string stop_error;
      if (!stream->Stop(stop_error)) {
        if (error.empty()) error = stop_error.empty() ? "Cannot stop capture" : stop_error;
      }
      stream.reset();
    }
    if (session->cancel && error.empty()) {
      // Only the backend's explicit cancellation path has no error. Do not
      // hide an independent encoder/write failure racing with Cancel().
      encoder.reset();
      finish_state = output.Discard(error) ? ScreenRecordingState::Cancelled : ScreenRecordingState::Failed;
    } else if (error.empty() && have_frame && session->stop) {
      double duration;
      {
        std::lock_guard<std::mutex> lock(session->mutex);
        duration = std::max(last_time + 0.001,
            std::chrono::duration<double>(session->stopped_at - first_time).count());
      }
      if (encoder->Finish(duration, error)) {
        encoder.reset();
        // The publication and destruction decisions share this lock. A dead
        // recorder cannot publish, and already published files are never removed.
        std::lock_guard<std::mutex> lock(session->mutex);
        if (!session->destroyed && !session->cancel && output.Publish(error)) {
          session->duration = duration;
          finish_state = ScreenRecordingState::Completed;
          session->state = finish_state;
        }
      }
    }
  } catch (const std::exception& e) { error = e.what(); }
  catch (...) { error = "Unexpected screen recording failure"; }
  if (stream) { std::string ignored; stream->Stop(ignored); }
  encoder.reset();
  if (finish_state != ScreenRecordingState::Completed) {
    std::string cleanup_error;
    if (!output.Discard(cleanup_error)) {
      if (!error.empty()) error += "; ";
      error += cleanup_error;
      finish_state = ScreenRecordingState::Failed;
    }
  }
  lease.reset();
  {
    std::lock_guard<std::mutex> lock(session->mutex);
    if (session->destroyed) return;
    session->state = finish_state;
  }
  if (finish_state == ScreenRecordingState::Failed) {
    if (error.empty()) error = "Screen recording failed";
    NATIVEAPI_LOG_ERROR("ScreenRecorder", "Recording failed: " << error);
  }
  Notify(session, finish_state, error);
}
}  // namespace

class ScreenRecorder::Impl {
 public:
  std::shared_ptr<RecordingSession> session = std::make_shared<RecordingSession>();
  std::mutex worker_mutex;
  std::thread worker;

  void JoinWorker() {
    std::thread to_join;
    {
      std::lock_guard<std::mutex> lock(worker_mutex);
      to_join.swap(worker);
    }
    if (to_join.joinable()) {
      if (to_join.get_id() == std::this_thread::get_id()) {
        to_join.detach();
      } else {
        to_join.join();
      }
    }
  }
};
ScreenRecorder::ScreenRecorder() : pimpl_(std::make_unique<Impl>()) {
  std::function<void(ScreenRecordingState, std::string)> notify =
      [this](ScreenRecordingState state, std::string message) {
        switch (state) {
          case ScreenRecordingState::Recording: Emit<ScreenRecordingStartedEvent>(); break;
          case ScreenRecordingState::Completed:
            Emit<ScreenRecordingCompletedEvent>(GetFilePath(), GetDuration()); break;
          case ScreenRecordingState::Cancelled: Emit<ScreenRecordingCancelledEvent>(); break;
          case ScreenRecordingState::Failed: Emit<ScreenRecordingFailedEvent>(message); break;
          default: break;
        }
      };
  pimpl_->session->notify = CreateGuardedCallback(std::move(notify));
}
ScreenRecorder::~ScreenRecorder() {
  ShutdownEmitter();
  auto session = pimpl_->session;
  {
    std::lock_guard<std::mutex> lock(session->mutex);
    session->destroyed = true;
    session->cancel = true;
  }
  pimpl_->JoinWorker();
}
bool ScreenRecorder::IsSupported() {
  try { return ScreenCapturer::IsSupported() && detail::CaptureEncodingSupported(); }
  catch (...) { return false; }
}
bool ScreenRecorder::Start(std::shared_ptr<CaptureSource> source, const std::string& path,
                           const ScreenRecordingOptions& options) {
  try {
    if (!IsSupported() || !detail::ValidRecordingPath(path) ||
        !detail::ValidRecordingOptions(options)) return false;
    auto session = pimpl_->session;
    std::shared_ptr<detail::CaptureLease> lease;
    {
      std::lock_guard<std::mutex> lock(session->mutex);
      if (session->state != ScreenRecordingState::Idle) return false;
      lease = std::make_shared<detail::CaptureLease>(std::move(source));
      if (!lease->target) return false;
      session->path = path;
      session->state = ScreenRecordingState::Starting;
    }
    // Always join outside session->mutex (which Record() acquires before exiting).
    pimpl_->JoinWorker();
    try {
      std::lock_guard<std::mutex> worker_lock(pimpl_->worker_mutex);
      pimpl_->worker = std::thread(Record, session, std::move(lease), options);
    } catch (...) {
      std::lock_guard<std::mutex> lock(session->mutex);
      session->state = ScreenRecordingState::Idle;
      session->path.clear();
      return false;
    }
    return true;
  } catch (...) { return false; }
}
bool ScreenRecorder::Stop() {
  auto session = pimpl_->session;
  std::lock_guard<std::mutex> lock(session->mutex);
  if (session->state != ScreenRecordingState::Recording) return false;
  session->state = ScreenRecordingState::Stopping;
  session->stopped_at = CaptureClock::now();
  session->stop = true;
  return true;
}
bool ScreenRecorder::Cancel() {
  auto session = pimpl_->session;
  std::lock_guard<std::mutex> lock(session->mutex);
  if (session->state != ScreenRecordingState::Starting &&
      session->state != ScreenRecordingState::Recording) return false;
  session->state = ScreenRecordingState::Stopping;
  session->cancel = true;
  return true;
}
ScreenRecordingState ScreenRecorder::GetState() const {
  std::lock_guard<std::mutex> lock(pimpl_->session->mutex);
  return pimpl_->session->state;
}
bool ScreenRecorder::IsActive() const {
  auto state = GetState();
  return state == ScreenRecordingState::Starting || state == ScreenRecordingState::Recording ||
      state == ScreenRecordingState::Stopping;
}
double ScreenRecorder::GetDuration() const {
  std::lock_guard<std::mutex> lock(pimpl_->session->mutex);
  return pimpl_->session->duration;
}
std::string ScreenRecorder::GetFilePath() const {
  std::lock_guard<std::mutex> lock(pimpl_->session->mutex);
  return pimpl_->session->path;
}
}  // namespace nativeapi
