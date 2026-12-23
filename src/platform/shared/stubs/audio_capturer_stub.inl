#include "../../../audio_capturer_impl.h"

namespace nativeapi {
namespace detail {
AudioCapabilities AudioBackend() { return {}; }
std::vector<AudioApplication> AudioApplications() { return {}; }
std::string StreamAudio(const std::shared_ptr<AudioSession>&, uint32_t, bool) {
  return "System audio capture is unavailable";
}
}  // namespace detail
}  // namespace nativeapi
