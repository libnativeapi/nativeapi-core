#include "../../../audio_recorder_impl.h"

namespace nativeapi {

struct AudioRecorder::Impl::Platform {};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return false;
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat) {
  return false;
}

void AudioRecorder::Impl::PlatformInit() {
  platform = new Platform();
}

void AudioRecorder::Impl::PlatformDestroy() {
  delete platform;
  platform = nullptr;
}

bool AudioRecorder::Impl::PlatformStartToFile(const AudioFileRecordOptions&) {
  return false;
}

bool AudioRecorder::Impl::PlatformStartStream(const AudioStreamRecordOptions&) {
  return false;
}

bool AudioRecorder::Impl::PlatformPause() {
  return false;
}

bool AudioRecorder::Impl::PlatformResume() {
  return false;
}

bool AudioRecorder::Impl::PlatformStop(std::string&, double&, std::string&) {
  return false;
}

bool AudioRecorder::Impl::PlatformCancel() {
  return false;
}

double AudioRecorder::Impl::PlatformGetDuration() const {
  return 0.0;
}

}  // namespace nativeapi
