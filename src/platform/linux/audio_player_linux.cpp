#include "../../audio_player_impl.h"
#include "../../foundation/log.h"

#include <dlfcn.h>
#include <glib-object.h>
#include <glib.h>
#include <sys/stat.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace nativeapi {
namespace {

// Minimal GStreamer 1.0 ABI declarations loaded dynamically via dlopen() so builds
// never require libgstreamer1.0-dev and systems without GStreamer degrade cleanly.
struct GstElement;
struct GstBus;
struct GstElementFactory;

struct GstMiniObject {
  GType type;
  gint refcount;
  gint lockstate;
  guint flags;
  void* copy;
  void* dispose;
  void* free;
  guint priv_uint;
  gpointer priv_pointer;
};

struct GstMessage {
  GstMiniObject mini_object;
  guint32 type;
  guint64 timestamp;
  gpointer src;
  guint32 seqnum;
  GMutex lock;
  GCond cond;
};

constexpr int kGstStateNull = 1;
constexpr int kGstStatePaused = 3;
constexpr int kGstStatePlaying = 4;

constexpr int kGstFormatTime = 3;
constexpr int kGstSeekFlagFlush = 1 << 0;
constexpr int kGstSeekFlagAccurate = 1 << 1;
constexpr int kGstSeekTypeNone = 0;
constexpr int kGstSeekTypeSet = 1;

constexpr guint32 kGstMessageEos = 1u << 0;
constexpr guint32 kGstMessageError = 1u << 1;
constexpr guint32 kGstMessageDurationChanged = 1u << 20;
constexpr guint32 kGstMessageAsyncDone = 1u << 21;

constexpr guint64 kGstSecond = 1000000000ULL;
constexpr guint64 kGstPollTimeoutNs = 50000000ULL;  // 50 ms
constexpr gint kGstPlayFlagAudio = 1 << 1;

struct GstApi {
  void* handle = nullptr;
  bool available = false;

  gboolean (*init_check)(int*, char***, GError**) = nullptr;
  GstElementFactory* (*element_factory_find)(const gchar*) = nullptr;
  GstElement* (*element_factory_make)(const gchar*, const gchar*) = nullptr;
  int (*element_set_state)(GstElement*, int) = nullptr;
  GstBus* (*element_get_bus)(GstElement*) = nullptr;
  void (*bus_set_flushing)(GstBus*, gboolean) = nullptr;
  GstMessage* (*bus_timed_pop_filtered)(GstBus*, guint64, guint32) = nullptr;
  void (*message_parse_error)(GstMessage*, GError**, gchar**) = nullptr;
  void (*mini_object_unref)(void*) = nullptr;
  void (*object_unref)(gpointer) = nullptr;
  gboolean (*element_query_duration)(GstElement*, int, gint64*) = nullptr;
  gboolean (*element_query_position)(GstElement*, int, gint64*) = nullptr;
  gboolean (*element_seek)(GstElement*,
                           gdouble,
                           int,
                           int,
                           int,
                           gint64,
                           int,
                           gint64) = nullptr;
};

const GstApi& GetGstApi() {
  static GstApi api = []() {
    GstApi out;
    out.handle = dlopen("libgstreamer-1.0.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!out.handle) {
      return out;
    }

    auto load = [&](auto& fn, const char* symbol) -> bool {
      fn = reinterpret_cast<std::decay_t<decltype(fn)>>(dlsym(out.handle, symbol));
      return fn != nullptr;
    };

    const bool loaded = load(out.init_check, "gst_init_check") &&
                        load(out.element_factory_find, "gst_element_factory_find") &&
                        load(out.element_factory_make, "gst_element_factory_make") &&
                        load(out.element_set_state, "gst_element_set_state") &&
                        load(out.element_get_bus, "gst_element_get_bus") &&
                        load(out.bus_set_flushing, "gst_bus_set_flushing") &&
                        load(out.bus_timed_pop_filtered, "gst_bus_timed_pop_filtered") &&
                        load(out.message_parse_error, "gst_message_parse_error") &&
                        load(out.mini_object_unref, "gst_mini_object_unref") &&
                        load(out.object_unref, "gst_object_unref") &&
                        load(out.element_query_duration, "gst_element_query_duration") &&
                        load(out.element_query_position, "gst_element_query_position") &&
                        load(out.element_seek, "gst_element_seek");
    if (!loaded) {
      dlclose(out.handle);
      out.handle = nullptr;
      return out;
    }

    GError* err = nullptr;
    if (!out.init_check(nullptr, nullptr, &err)) {
      if (err) {
        g_error_free(err);
      }
      dlclose(out.handle);
      out.handle = nullptr;
      return out;
    }

    GstElementFactory* playbin_factory = out.element_factory_find("playbin");
    if (!playbin_factory) {
      return out;
    }
    out.object_unref(playbin_factory);
    // GTK 4 pulls in gstreamer-plugins-base (which provides playbin) without
    // gstreamer-plugins-good (autoaudiosink / wavparse). Require autoaudiosink
    // so minimal headless environments report unsupported accurately.
    GstElementFactory* sink_factory = out.element_factory_find("autoaudiosink");
    if (!sink_factory) {
      return out;
    }
    out.object_unref(sink_factory);
    out.available = true;
    return out;
  }();
  return api;
}

double QueryDurationSeconds(const GstApi& gst, GstElement* playbin) {
  if (!playbin) {
    return 0.0;
  }
  gint64 dur_ns = -1;
  if (gst.element_query_duration(playbin, kGstFormatTime, &dur_ns) && dur_ns > 0) {
    return static_cast<double>(dur_ns) / static_cast<double>(kGstSecond);
  }
  return 0.0;
}

double QueryPositionSeconds(const GstApi& gst, GstElement* playbin) {
  if (!playbin) {
    return 0.0;
  }
  gint64 pos_ns = -1;
  if (gst.element_query_position(playbin, kGstFormatTime, &pos_ns) && pos_ns >= 0) {
    return static_cast<double>(pos_ns) / static_cast<double>(kGstSecond);
  }
  return 0.0;
}

bool SeekWithRate(const GstApi& gst, GstElement* playbin, double position_seconds, double rate) {
  if (!playbin) {
    return false;
  }
  const gint64 pos_ns =
      static_cast<gint64>(std::llround(std::max(0.0, position_seconds) * kGstSecond));
  return gst.element_seek(playbin, rate, kGstFormatTime,
                          kGstSeekFlagFlush | kGstSeekFlagAccurate, kGstSeekTypeSet, pos_ns,
                          kGstSeekTypeNone, -1) != FALSE;
}

}  // namespace

struct AudioPlayer::Impl::Platform {
  explicit Platform(AudioPlayer::Impl* owner_impl) : impl(owner_impl) {}

  ~Platform() {
    Shutdown();
  }

  AudioPlayer::Impl* impl = nullptr;
  mutable std::mutex mutex;
  std::atomic<bool> stop_thread{false};
  bool alive = true;
  uint64_t generation = 0;

  AudioPlayerState state = AudioPlayerState::Idle;
  double volume = 1.0;
  double playback_rate = 1.0;
  bool is_looping = false;
  double duration = 0.0;

  bool ready = false;
  bool pending_play = false;
  bool has_pending_seek = false;
  double pending_seek_seconds = 0.0;

  GstElement* playbin = nullptr;
  GstBus* bus = nullptr;
  std::thread bus_thread;

  void TransitionLocked(AudioPlayerState next, bool& should_emit) {
    if (state != next) {
      state = next;
      should_emit = alive;
    } else {
      should_emit = false;
    }
  }

  void BusLoop() {
    const auto& gst = GetGstApi();
    constexpr guint32 kFilter =
        kGstMessageEos | kGstMessageError | kGstMessageDurationChanged | kGstMessageAsyncDone;

    while (!stop_thread.load(std::memory_order_acquire)) {
      GstBus* local_bus = nullptr;
      {
        std::lock_guard<std::mutex> lock(mutex);
        local_bus = bus;
      }
      if (!local_bus) {
        break;
      }

      GstMessage* msg = gst.bus_timed_pop_filtered(local_bus, kGstPollTimeoutNs, kFilter);
      if (!msg) {
        continue;
      }

      const guint32 msg_type = msg->type;
      if (msg_type == kGstMessageAsyncDone) {
        double rate = 1.0;
        bool should_play = false;
        bool has_seek = false;
        double seek_target = 0.0;
        bool emit_state = false;
        AudioPlayerState next_state = AudioPlayerState::Ready;
        AudioPlayer::Impl* local_impl = nullptr;
        GstElement* pb = nullptr;
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (alive && !ready && state == AudioPlayerState::Loading && playbin) {
            ready = true;
            pb = playbin;
            const double dur = QueryDurationSeconds(gst, pb);
            if (dur > 0.0) {
              duration = dur;
            }
            rate = playback_rate;
            should_play = pending_play;
            pending_play = false;
            if (has_pending_seek) {
              has_seek = true;
              seek_target = audio_player_internal::ClampSeekPosition(pending_seek_seconds, duration);
              has_pending_seek = false;
            }
            next_state = should_play ? AudioPlayerState::Playing : AudioPlayerState::Ready;
            TransitionLocked(next_state, emit_state);
            if (emit_state) {
              local_impl = impl;
            }
          }
        }
        if (pb) {
          if (has_seek || std::fabs(rate - 1.0) > 1e-6) {
            SeekWithRate(gst, pb, has_seek ? seek_target : 0.0, rate);
          }
          if (should_play) {
            gst.element_set_state(pb, kGstStatePlaying);
          }
        }
        if (emit_state && local_impl) {
          local_impl->EmitStateChanged(next_state);
        }
      } else if (msg_type == kGstMessageDurationChanged) {
        std::lock_guard<std::mutex> lock(mutex);
        if (alive && playbin) {
          const double dur = QueryDurationSeconds(gst, playbin);
          if (dur > 0.0) {
            duration = dur;
          }
        }
      } else if (msg_type == kGstMessageEos) {
        bool looping = false;
        double rate = 1.0;
        GstElement* pb = nullptr;
        bool emit_state = false;
        bool emit_completed = false;
        AudioPlayer::Impl* local_impl = nullptr;
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (alive && ready && playbin) {
            looping = is_looping;
            rate = playback_rate;
            pb = playbin;
            if (!looping) {
              TransitionLocked(AudioPlayerState::Completed, emit_state);
              emit_completed = alive;
              local_impl = impl;
            }
          }
        }
        if (looping && pb) {
          SeekWithRate(gst, pb, 0.0, rate);
          gst.element_set_state(pb, kGstStatePlaying);
        } else if (pb) {
          gst.element_set_state(pb, kGstStatePaused);
          if (local_impl) {
            if (emit_state) {
              local_impl->EmitStateChanged(AudioPlayerState::Completed);
            }
            if (emit_completed) {
              local_impl->EmitCompleted();
            }
          }
        }
      } else if (msg_type == kGstMessageError) {
        GError* err = nullptr;
        gchar* debug = nullptr;
        gst.message_parse_error(msg, &err, &debug);
        std::string message = (err && err->message) ? err->message : "GStreamer playback error";
        if (err) {
          g_error_free(err);
        }
        if (debug) {
          g_free(debug);
        }

        bool emit_state = false;
        GstElement* pb = nullptr;
        AudioPlayer::Impl* local_impl = nullptr;
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (alive) {
            ready = false;
            pending_play = false;
            has_pending_seek = false;
            pb = playbin;
            TransitionLocked(AudioPlayerState::Error, emit_state);
            local_impl = impl;
          }
        }
        if (pb) {
          gst.element_set_state(pb, kGstStateNull);
        }
        if (local_impl) {
          if (emit_state) {
            local_impl->EmitStateChanged(AudioPlayerState::Error);
          }
          local_impl->EmitFailed(message);
        }
      }

      gst.mini_object_unref(msg);
    }
  }

  bool EnsurePipelineLocked() {
    if (playbin) {
      return true;
    }
    const auto& gst = GetGstApi();
    if (!gst.available) {
      return false;
    }
    playbin = gst.element_factory_make("playbin", nullptr);
    if (!playbin) {
      return false;
    }

    // Audio-only mode and optional pitch-preserving scaletempo filter.
    g_object_set(playbin, "flags", kGstPlayFlagAudio, "volume", volume, nullptr);
    if (GstElement* scaletempo = gst.element_factory_make("scaletempo", nullptr)) {
      g_object_set(playbin, "audio-filter", scaletempo, nullptr);
    }

    bus = gst.element_get_bus(playbin);
    if (!bus) {
      gst.object_unref(playbin);
      playbin = nullptr;
      return false;
    }

    stop_thread.store(false, std::memory_order_release);
    bus_thread = std::thread(&Platform::BusLoop, this);
    return true;
  }

  bool LoadUri(const std::string& uri) {
    const auto& gst = GetGstApi();
    if (!gst.available || uri.empty()) {
      return false;
    }

    bool emit_loading = false;
    AudioPlayer::Impl* local_impl = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!alive || !EnsurePipelineLocked()) {
        return false;
      }
      ++generation;
      ready = false;
      pending_play = false;
      has_pending_seek = false;
      duration = 0.0;

      gst.element_set_state(playbin, kGstStateNull);
      if (bus) {
        gst.bus_set_flushing(bus, TRUE);
        gst.bus_set_flushing(bus, FALSE);
      }
      g_object_set(playbin, "uri", uri.c_str(), "volume", volume, nullptr);
      TransitionLocked(AudioPlayerState::Loading, emit_loading);
      if (emit_loading) {
        local_impl = impl;
      }
      // Async preroll to PAUSED (non-blocking).
      gst.element_set_state(playbin, kGstStatePaused);
    }

    if (emit_loading && local_impl) {
      local_impl->EmitStateChanged(AudioPlayerState::Loading);
    }
    return true;
  }

  void Shutdown() {
    const auto& gst = GetGstApi();
    stop_thread.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(mutex);
      alive = false;
      impl = nullptr;
      if (playbin && gst.available) {
        gst.element_set_state(playbin, kGstStateNull);
      }
    }
    if (bus_thread.joinable()) {
      bus_thread.join();
    }
    std::lock_guard<std::mutex> lock(mutex);
    if (bus && gst.available) {
      gst.object_unref(bus);
      bus = nullptr;
    }
    if (playbin && gst.available) {
      gst.object_unref(playbin);
      playbin = nullptr;
    }
  }
};

bool AudioPlayer::IsSupported() {
  return GetGstApi().available;
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}

AudioPlayer::Impl::~Impl() = default;

bool AudioPlayer::Impl::SetSourceFile(const std::string& file_path) {
  std::string uri;
  if (audio_player_internal::StartsWithCaseInsensitive(file_path, "file://")) {
    gchar* local = g_filename_from_uri(file_path.c_str(), nullptr, nullptr);
    if (!local) {
      return false;
    }
    struct stat st {};
    const bool exists = (stat(local, &st) == 0 && !S_ISDIR(st.st_mode));
    g_free(local);
    if (!exists) {
      return false;
    }
    uri = file_path;
  } else {
    char* resolved = realpath(file_path.c_str(), nullptr);
    if (!resolved) {
      return false;
    }
    struct stat st {};
    const bool exists = (stat(resolved, &st) == 0 && !S_ISDIR(st.st_mode));
    if (!exists) {
      std::free(resolved);
      return false;
    }
    gchar* guri = g_filename_to_uri(resolved, nullptr, nullptr);
    std::free(resolved);
    if (!guri) {
      return false;
    }
    uri = guri;
    g_free(guri);
  }
  return platform->LoadUri(uri);
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string& url) {
  return platform->LoadUri(url);
}

bool AudioPlayer::Impl::Play() {
  const auto& gst = GetGstApi();
  if (!gst.available) {
    return false;
  }

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    auto& p = *platform;
    if (!p.alive || p.state == AudioPlayerState::Idle || p.state == AudioPlayerState::Error) {
      return false;
    }
    if (p.state == AudioPlayerState::Loading || !p.ready) {
      p.pending_play = true;
      return true;
    }
    if (p.state == AudioPlayerState::Playing) {
      return true;
    }
    if (!p.playbin) {
      return false;
    }
    if (p.state == AudioPlayerState::Completed) {
      SeekWithRate(gst, p.playbin, 0.0, p.playback_rate);
    }
    gst.element_set_state(p.playbin, kGstStatePlaying);
    p.TransitionLocked(AudioPlayerState::Playing, emit_state);
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Playing);
  }
  return true;
}

bool AudioPlayer::Impl::Pause() {
  const auto& gst = GetGstApi();
  if (!gst.available) {
    return false;
  }

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    auto& p = *platform;
    p.pending_play = false;
    if (p.state == AudioPlayerState::Paused) {
      return true;
    }
    if (p.state != AudioPlayerState::Playing || !p.playbin) {
      return false;
    }
    gst.element_set_state(p.playbin, kGstStatePaused);
    p.TransitionLocked(AudioPlayerState::Paused, emit_state);
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

bool AudioPlayer::Impl::Stop() {
  const auto& gst = GetGstApi();
  if (!gst.available) {
    return false;
  }

  bool emit_state = false;
  AudioPlayerState next_state = AudioPlayerState::Ready;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    auto& p = *platform;
    if (p.state == AudioPlayerState::Idle) {
      return false;
    }
    p.pending_play = false;
    p.has_pending_seek = false;

    if (p.state == AudioPlayerState::Loading || p.state == AudioPlayerState::Error || !p.ready) {
      if (p.playbin) {
        gst.element_set_state(p.playbin, kGstStateNull);
      }
      if (p.bus) {
        gst.bus_set_flushing(p.bus, TRUE);
        gst.bus_set_flushing(p.bus, FALSE);
      }
      p.ready = false;
      p.duration = 0.0;
      next_state = AudioPlayerState::Idle;
      p.TransitionLocked(next_state, emit_state);
    } else if (p.playbin) {
      gst.element_set_state(p.playbin, kGstStatePaused);
      SeekWithRate(gst, p.playbin, 0.0, p.playback_rate);
      next_state = AudioPlayerState::Ready;
      p.TransitionLocked(next_state, emit_state);
    }
  }

  if (emit_state) {
    EmitStateChanged(next_state);
  }
  return true;
}

bool AudioPlayer::Impl::Seek(double position_seconds) {
  const auto& gst = GetGstApi();
  if (!gst.available) {
    return false;
  }

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    auto& p = *platform;
    if (p.state == AudioPlayerState::Idle || p.state == AudioPlayerState::Error) {
      return false;
    }
    if (p.state == AudioPlayerState::Loading || !p.ready) {
      p.has_pending_seek = true;
      p.pending_seek_seconds = position_seconds;
      return true;
    }
    if (!p.playbin) {
      return false;
    }
    const double clamped =
        audio_player_internal::ClampSeekPosition(position_seconds, p.duration);
    if (!SeekWithRate(gst, p.playbin, clamped, p.playback_rate)) {
      return false;
    }
    if (p.state == AudioPlayerState::Completed) {
      p.TransitionLocked(AudioPlayerState::Paused, emit_state);
    }
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

void AudioPlayer::Impl::SetVolume(double volume) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->volume = volume;
  if (platform->playbin) {
    g_object_set(platform->playbin, "volume", volume, nullptr);
  }
}

double AudioPlayer::Impl::GetVolume() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->volume;
}

bool AudioPlayer::Impl::SetPlaybackRate(double rate) {
  const auto& gst = GetGstApi();
  if (!gst.available) {
    return false;
  }
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->playback_rate = rate;
  if (platform->playbin && platform->ready) {
    const double pos = QueryPositionSeconds(gst, platform->playbin);
    SeekWithRate(gst, platform->playbin, pos, rate);
  }
  return true;
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->playback_rate;
}

void AudioPlayer::Impl::SetLooping(bool is_looping) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->is_looping = is_looping;
}

bool AudioPlayer::Impl::IsLooping() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->is_looping;
}

double AudioPlayer::Impl::GetDuration() const {
  const auto& gst = GetGstApi();
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (platform->duration > 0.0) {
    return platform->duration;
  }
  if (platform->playbin && platform->ready && gst.available) {
    const double dur = QueryDurationSeconds(gst, platform->playbin);
    if (dur > 0.0) {
      platform->duration = dur;
      return dur;
    }
  }
  return 0.0;
}

double AudioPlayer::Impl::GetPosition() const {
  const auto& gst = GetGstApi();
  std::lock_guard<std::mutex> lock(platform->mutex);
  const auto& p = *platform;
  if (p.state == AudioPlayerState::Idle || p.state == AudioPlayerState::Error) {
    return 0.0;
  }
  if (p.state == AudioPlayerState::Loading || !p.ready) {
    return p.has_pending_seek ? p.pending_seek_seconds : 0.0;
  }
  if (p.state == AudioPlayerState::Completed) {
    return p.duration;
  }
  if (!p.playbin || !gst.available) {
    return 0.0;
  }
  double pos = QueryPositionSeconds(gst, p.playbin);
  if (p.duration > 0.0 && pos > p.duration) {
    pos = p.duration;
  }
  return pos;
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->state;
}

}  // namespace nativeapi
