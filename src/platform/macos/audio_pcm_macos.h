#pragma once

#include <CoreMedia/CoreMedia.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace nativeapi::detail {
// ScreenCaptureKit sends Float32 PCM, usually in non-interleaved planes.
// Converts to signed 16-bit little-endian interleaved PCM at target_sample_rate
// and target_channels (1 = mono, 2 = stereo), downmixing/upmixing and resampling
// when the stream format differs from the requested output format.
inline bool ConvertAudioPCM(const AudioStreamBasicDescription& format,
                            const AudioBufferList& buffers,
                            size_t frames,
                            std::vector<int16_t>& pcm,
                            int target_sample_rate = 48000,
                            int target_channels = 2) {
  if (format.mFormatID != kAudioFormatLinearPCM ||
      !(format.mFormatFlags & kAudioFormatFlagIsFloat) || format.mBitsPerChannel != 32 ||
      format.mSampleRate < 8000.0 || format.mSampleRate > 192000.0 ||
      format.mChannelsPerFrame < 1 || format.mChannelsPerFrame > 2 ||
      target_sample_rate < 8000 || target_sample_rate > 192000 ||
      (target_channels != 1 && target_channels != 2) || !frames ||
      frames > static_cast<size_t>(std::ceil(format.mSampleRate)))
    return false;

  const size_t input_channels = static_cast<size_t>(format.mChannelsPerFrame);
  const bool planar = (format.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0;
  if (buffers.mNumberBuffers != (planar ? input_channels : 1))
    return false;
  for (unsigned i = 0; i < buffers.mNumberBuffers; ++i) {
    const auto& buffer = buffers.mBuffers[i];
    if (!buffer.mData ||
        buffer.mDataByteSize < frames * (planar ? 1 : input_channels) * sizeof(float))
      return false;
  }

  auto read_sample = [&](size_t frame_index, size_t channel_index) -> float {
    const auto* data =
        static_cast<const float*>(buffers.mBuffers[planar ? channel_index : 0].mData);
    const float sample = data[planar ? frame_index : (frame_index * input_channels + channel_index)];
    return std::isfinite(sample) ? sample : 0.0f;
  };

  auto read_target_channel = [&](size_t frame_index, size_t out_channel) -> float {
    if (input_channels == static_cast<size_t>(target_channels))
      return read_sample(frame_index, out_channel);
    if (input_channels == 2 && target_channels == 1)
      return 0.5f * (read_sample(frame_index, 0) + read_sample(frame_index, 1));
    // input_channels == 1 && target_channels == 2: duplicate mono to both channels.
    return read_sample(frame_index, 0);
  };

  auto to_int16 = [](float sample) -> int16_t {
    return std::isfinite(sample)
               ? static_cast<int16_t>(std::clamp(sample * 32768.0f, -32768.0f, 32767.0f))
               : 0;
  };

  const size_t out_channels = static_cast<size_t>(target_channels);
  const double rate_diff = std::abs(format.mSampleRate - static_cast<double>(target_sample_rate));
  if (rate_diff < 1.0) {
    pcm.resize(frames * out_channels);
    for (size_t f = 0; f < frames; ++f) {
      for (size_t c = 0; c < out_channels; ++c) {
        pcm[f * out_channels + c] = to_int16(read_target_channel(f, c));
      }
    }
    return true;
  }

  const double ratio = format.mSampleRate / static_cast<double>(target_sample_rate);
  const size_t out_frames =
      std::max<size_t>(1, static_cast<size_t>(std::llround(static_cast<double>(frames) / ratio)));
  pcm.resize(out_frames * out_channels);
  for (size_t f = 0; f < out_frames; ++f) {
    const double src_pos = static_cast<double>(f) * ratio;
    const size_t idx0 = std::min(static_cast<size_t>(src_pos), frames - 1);
    const size_t idx1 = std::min(idx0 + 1, frames - 1);
    const float frac = static_cast<float>(src_pos - static_cast<double>(idx0));
    for (size_t c = 0; c < out_channels; ++c) {
      const float s0 = read_target_channel(idx0, c);
      const float s1 = read_target_channel(idx1, c);
      pcm[f * out_channels + c] = to_int16(s0 + (s1 - s0) * frac);
    }
  }
  return true;
}
}  // namespace nativeapi::detail
