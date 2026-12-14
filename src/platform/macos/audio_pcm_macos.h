#pragma once

#include <CoreMedia/CoreMedia.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace nativeapi::detail {
// ScreenCaptureKit sends Float32 PCM, usually in two non-interleaved planes.
inline bool ConvertAudioPCM(const AudioStreamBasicDescription& format,
                            const AudioBufferList& buffers,
                            size_t frames,
                            std::vector<int16_t>& pcm) {
  if (format.mFormatID != kAudioFormatLinearPCM || format.mSampleRate != 48000 ||
      !(format.mFormatFlags & kAudioFormatFlagIsFloat) || format.mBitsPerChannel != 32 ||
      format.mChannelsPerFrame != 2 || !frames || frames > 48000)
    return false;
  const bool planar = format.mFormatFlags & kAudioFormatFlagIsNonInterleaved;
  if (buffers.mNumberBuffers != (planar ? 2 : 1))
    return false;
  for (unsigned i = 0; i < buffers.mNumberBuffers; ++i) {
    const auto& buffer = buffers.mBuffers[i];
    if (!buffer.mData || buffer.mDataByteSize < frames * (planar ? 1 : 2) * sizeof(float))
      return false;
  }
  pcm.resize(frames * 2);
  for (size_t i = 0; i < pcm.size(); ++i) {
    const auto* data = static_cast<const float*>(buffers.mBuffers[planar ? i % 2 : 0].mData);
    float sample = data[planar ? i / 2 : i];
    pcm[i] = std::isfinite(sample)
                 ? static_cast<int16_t>(std::clamp(sample * 32768.f, -32768.f, 32767.f))
                 : 0;
  }
  return true;
}
}  // namespace nativeapi::detail
