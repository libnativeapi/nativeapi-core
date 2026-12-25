#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_session_impl.h"

#include <gio/gio.h>
#include <glib.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace nativeapi {
namespace {

constexpr char kMprisObjectPath[] = "/org/mpris/MediaPlayer2";
constexpr char kMprisPlayerInterface[] = "org.mpris.MediaPlayer2.Player";
constexpr char kMprisTrackId[] = "/org/mpris/MediaPlayer2/Track/1";
constexpr char kMprisNoTrackId[] = "/org/mpris/MediaPlayer2/TrackList/NoTrack";

constexpr char kMprisIntrospectionXml[] = R"xml(
<node>
  <interface name='org.mpris.MediaPlayer2'>
    <method name='Raise'/>
    <method name='Quit'/>
    <property name='CanQuit' type='b' access='read'/>
    <property name='CanRaise' type='b' access='read'/>
    <property name='HasTrackList' type='b' access='read'/>
    <property name='Identity' type='s' access='read'/>
    <property name='SupportedUriSchemes' type='as' access='read'/>
    <property name='SupportedMimeTypes' type='as' access='read'/>
  </interface>
  <interface name='org.mpris.MediaPlayer2.Player'>
    <method name='Next'/>
    <method name='Previous'/>
    <method name='Pause'/>
    <method name='PlayPause'/>
    <method name='Stop'/>
    <method name='Play'/>
    <method name='Seek'>
      <arg direction='in' name='Offset' type='x'/>
    </method>
    <method name='SetPosition'>
      <arg direction='in' name='TrackId' type='o'/>
      <arg direction='in' name='Position' type='x'/>
    </method>
    <method name='OpenUri'>
      <arg direction='in' name='Uri' type='s'/>
    </method>
    <signal name='Seeked'>
      <arg name='Position' type='x'/>
    </signal>
    <property name='PlaybackStatus' type='s' access='read'/>
    <property name='Rate' type='d' access='readwrite'/>
    <property name='Metadata' type='a{sv}' access='read'/>
    <property name='Volume' type='d' access='readwrite'/>
    <property name='Position' type='x' access='read'/>
    <property name='MinimumRate' type='d' access='read'/>
    <property name='MaximumRate' type='d' access='read'/>
    <property name='CanGoNext' type='b' access='read'/>
    <property name='CanGoPrevious' type='b' access='read'/>
    <property name='CanPlay' type='b' access='read'/>
    <property name='CanPause' type='b' access='read'/>
    <property name='CanSeek' type='b' access='read'/>
    <property name='CanControl' type='b' access='read'/>
  </interface>
</node>
)xml";

bool HasCommand(uint32_t mask, MediaRemoteCommand cmd) {
  return (mask & media_session_internal::CommandMaskBit(cmd)) != 0;
}

}  // namespace

struct MediaSession::Impl::Platform {
  std::mutex mutex;
  MediaSession::Impl* owner_impl = nullptr;

  NowPlayingMetadata metadata;
  MediaPlaybackState playback_state = MediaPlaybackState::None;
  uint32_t enabled_commands = 0;
  bool active = false;

  std::string artwork_file_path;
  std::string artwork_file_uri;
  uint64_t artwork_seq = 0;

  GDBusConnection* connection = nullptr;
  GDBusNodeInfo* node_info = nullptr;
  guint root_registration_id = 0;
  guint player_registration_id = 0;
  guint bus_name_id = 0;

  std::string AppIdentity() const {
    const char* app_name = g_get_application_name();
    return (app_name && *app_name) ? std::string(app_name) : std::string("nativeapi");
  }

  void RemoveArtworkFileLocked() {
    if (!artwork_file_path.empty()) {
      std::remove(artwork_file_path.c_str());
      artwork_file_path.clear();
      artwork_file_uri.clear();
    }
  }

  void RefreshArtworkFileLocked() {
    RemoveArtworkFileLocked();
    if (!metadata.artwork)
      return;
    const char* tmp_dir = g_get_tmp_dir();
    if (!tmp_dir || !*tmp_dir)
      return;
    const std::string path = std::string(tmp_dir) + "/nativeapi-mpris-art-" +
                             std::to_string(static_cast<long long>(getpid())) + "-" +
                             std::to_string(++artwork_seq) + ".png";
    if (metadata.artwork->SaveToFile(path)) {
      artwork_file_path = path;
      gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
      if (uri) {
        artwork_file_uri = uri;
        g_free(uri);
      }
    }
  }

  GVariant* BuildMetadataVariantLocked() const {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));

    const bool has_track =
        !metadata.title.empty() || !metadata.artist.empty() || !metadata.album.empty() ||
        metadata.duration_seconds > 0.0 || metadata.artwork != nullptr;
    g_variant_builder_add(&builder, "{sv}", "mpris:trackid",
                          g_variant_new_object_path(has_track ? kMprisTrackId : kMprisNoTrackId));

    if (metadata.duration_seconds > 0.0) {
      g_variant_builder_add(
          &builder, "{sv}", "mpris:length",
          g_variant_new_int64(media_session_internal::SecondsToMicroseconds(metadata.duration_seconds)));
    }
    if (!metadata.title.empty()) {
      g_variant_builder_add(&builder, "{sv}", "xesam:title",
                            g_variant_new_string(metadata.title.c_str()));
    }
    if (!metadata.artist.empty()) {
      GVariantBuilder artist_builder;
      g_variant_builder_init(&artist_builder, G_VARIANT_TYPE("as"));
      g_variant_builder_add(&artist_builder, "s", metadata.artist.c_str());
      g_variant_builder_add(&builder, "{sv}", "xesam:artist",
                            g_variant_builder_end(&artist_builder));
    }
    if (!metadata.album.empty()) {
      g_variant_builder_add(&builder, "{sv}", "xesam:album",
                            g_variant_new_string(metadata.album.c_str()));
    }
    if (!artwork_file_uri.empty()) {
      g_variant_builder_add(&builder, "{sv}", "mpris:artUrl",
                            g_variant_new_string(artwork_file_uri.c_str()));
    }
    return g_variant_builder_end(&builder);
  }

  void EmitPropertiesChangedLocked() {
    if (!connection || player_registration_id == 0)
      return;

    GVariantBuilder changed;
    g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(
        &changed, "{sv}", "PlaybackStatus",
        g_variant_new_string(media_session_internal::MprisPlaybackStatus(playback_state)));
    g_variant_builder_add(
        &changed, "{sv}", "Rate",
        g_variant_new_double(
            media_session_internal::EffectivePlaybackRate(playback_state, metadata.playback_rate)));
    g_variant_builder_add(&changed, "{sv}", "Metadata", BuildMetadataVariantLocked());
    g_variant_builder_add(
        &changed, "{sv}", "Position",
        g_variant_new_int64(media_session_internal::SecondsToMicroseconds(metadata.elapsed_seconds)));
    g_variant_builder_add(
        &changed, "{sv}", "CanGoNext",
        g_variant_new_boolean(HasCommand(enabled_commands, MediaRemoteCommand::NextTrack)));
    g_variant_builder_add(
        &changed, "{sv}", "CanGoPrevious",
        g_variant_new_boolean(HasCommand(enabled_commands, MediaRemoteCommand::PreviousTrack)));
    g_variant_builder_add(
        &changed, "{sv}", "CanPlay",
        g_variant_new_boolean(HasCommand(enabled_commands, MediaRemoteCommand::Play) ||
                              HasCommand(enabled_commands, MediaRemoteCommand::TogglePlayPause)));
    g_variant_builder_add(
        &changed, "{sv}", "CanPause",
        g_variant_new_boolean(HasCommand(enabled_commands, MediaRemoteCommand::Pause) ||
                              HasCommand(enabled_commands, MediaRemoteCommand::TogglePlayPause)));
    g_variant_builder_add(
        &changed, "{sv}", "CanSeek",
        g_variant_new_boolean(HasCommand(enabled_commands, MediaRemoteCommand::SeekTo) ||
                              HasCommand(enabled_commands, MediaRemoteCommand::SeekForward) ||
                              HasCommand(enabled_commands, MediaRemoteCommand::SeekBackward)));

    GVariantBuilder invalidated;
    g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));

    g_dbus_connection_emit_signal(
        connection, nullptr, kMprisObjectPath, "org.freedesktop.DBus.Properties",
        "PropertiesChanged",
        g_variant_new("(sa{sv}as)", kMprisPlayerInterface, &changed, &invalidated), nullptr);
  }

  static void OnRootMethodCall(GDBusConnection*,
                               const gchar*,
                               const gchar*,
                               const gchar*,
                               const gchar*,
                               GVariant*,
                               GDBusMethodInvocation* invocation,
                               gpointer) {
    g_dbus_method_invocation_return_value(invocation, nullptr);
  }

  static GVariant* OnRootGetProperty(GDBusConnection*,
                                     const gchar*,
                                     const gchar*,
                                     const gchar*,
                                     const gchar* property_name,
                                     GError**,
                                     gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    if (g_str_equal(property_name, "CanQuit") || g_str_equal(property_name, "CanRaise") ||
        g_str_equal(property_name, "HasTrackList")) {
      return g_variant_new_boolean(FALSE);
    }
    if (g_str_equal(property_name, "Identity")) {
      return g_variant_new_string(self->AppIdentity().c_str());
    }
    if (g_str_equal(property_name, "SupportedUriSchemes") ||
        g_str_equal(property_name, "SupportedMimeTypes")) {
      GVariantBuilder empty;
      g_variant_builder_init(&empty, G_VARIANT_TYPE("as"));
      return g_variant_builder_end(&empty);
    }
    return nullptr;
  }

  static void OnPlayerMethodCall(GDBusConnection*,
                                 const gchar*,
                                 const gchar*,
                                 const gchar*,
                                 const gchar* method_name,
                                 GVariant* parameters,
                                 GDBusMethodInvocation* invocation,
                                 gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    uint32_t mask = 0;
    MediaPlaybackState pb = MediaPlaybackState::None;
    double elapsed = 0.0;
    MediaSession::Impl* impl = nullptr;
    {
      std::lock_guard<std::mutex> lock(self->mutex);
      mask = self->enabled_commands;
      pb = self->playback_state;
      elapsed = self->metadata.elapsed_seconds;
      impl = self->owner_impl;
    }

    if (impl) {
      if (g_str_equal(method_name, "Play")) {
        if (HasCommand(mask, MediaRemoteCommand::Play)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::Play, 0.0);
        } else if (HasCommand(mask, MediaRemoteCommand::TogglePlayPause)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::TogglePlayPause, 0.0);
        }
      } else if (g_str_equal(method_name, "Pause")) {
        if (HasCommand(mask, MediaRemoteCommand::Pause)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::Pause, 0.0);
        } else if (HasCommand(mask, MediaRemoteCommand::TogglePlayPause)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::TogglePlayPause, 0.0);
        }
      } else if (g_str_equal(method_name, "PlayPause")) {
        if (HasCommand(mask, MediaRemoteCommand::TogglePlayPause)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::TogglePlayPause, 0.0);
        } else if (pb == MediaPlaybackState::Playing &&
                   HasCommand(mask, MediaRemoteCommand::Pause)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::Pause, 0.0);
        } else if (HasCommand(mask, MediaRemoteCommand::Play)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::Play, 0.0);
        }
      } else if (g_str_equal(method_name, "Stop")) {
        if (HasCommand(mask, MediaRemoteCommand::Stop)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::Stop, 0.0);
        }
      } else if (g_str_equal(method_name, "Next")) {
        if (HasCommand(mask, MediaRemoteCommand::NextTrack)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::NextTrack, 0.0);
        }
      } else if (g_str_equal(method_name, "Previous")) {
        if (HasCommand(mask, MediaRemoteCommand::PreviousTrack)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::PreviousTrack, 0.0);
        }
      } else if (g_str_equal(method_name, "Seek") && parameters) {
        gint64 offset_us = 0;
        g_variant_get(parameters, "(x)", &offset_us);
        const double delta_sec = static_cast<double>(offset_us) / 1000000.0;
        if (offset_us >= 0 && HasCommand(mask, MediaRemoteCommand::SeekForward)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::SeekForward, std::abs(delta_sec));
        } else if (offset_us < 0 && HasCommand(mask, MediaRemoteCommand::SeekBackward)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::SeekBackward, std::abs(delta_sec));
        } else if (HasCommand(mask, MediaRemoteCommand::SeekTo)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::SeekTo,
                                  media_session_internal::SanitizeNonNegativeSeconds(elapsed + delta_sec));
        }
      } else if (g_str_equal(method_name, "SetPosition") && parameters) {
        const gchar* track_id = nullptr;
        gint64 position_us = 0;
        g_variant_get(parameters, "(&ox)", &track_id, &position_us);
        (void)track_id;
        if (HasCommand(mask, MediaRemoteCommand::SeekTo)) {
          impl->EmitRemoteCommand(MediaRemoteCommand::SeekTo,
                                  media_session_internal::MicrosecondsToSeconds(position_us));
        }
      }
    }

    g_dbus_method_invocation_return_value(invocation, nullptr);
  }

  static GVariant* OnPlayerGetProperty(GDBusConnection*,
                                       const gchar*,
                                       const gchar*,
                                       const gchar*,
                                       const gchar* property_name,
                                       GError**,
                                       gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    std::lock_guard<std::mutex> lock(self->mutex);

    if (g_str_equal(property_name, "PlaybackStatus")) {
      return g_variant_new_string(media_session_internal::MprisPlaybackStatus(self->playback_state));
    }
    if (g_str_equal(property_name, "Rate")) {
      return g_variant_new_double(media_session_internal::EffectivePlaybackRate(
          self->playback_state, self->metadata.playback_rate));
    }
    if (g_str_equal(property_name, "Metadata")) {
      return self->BuildMetadataVariantLocked();
    }
    if (g_str_equal(property_name, "Volume") || g_str_equal(property_name, "MinimumRate") ||
        g_str_equal(property_name, "MaximumRate")) {
      return g_variant_new_double(1.0);
    }
    if (g_str_equal(property_name, "Position")) {
      return g_variant_new_int64(
          media_session_internal::SecondsToMicroseconds(self->metadata.elapsed_seconds));
    }
    if (g_str_equal(property_name, "CanGoNext")) {
      return g_variant_new_boolean(HasCommand(self->enabled_commands, MediaRemoteCommand::NextTrack));
    }
    if (g_str_equal(property_name, "CanGoPrevious")) {
      return g_variant_new_boolean(
          HasCommand(self->enabled_commands, MediaRemoteCommand::PreviousTrack));
    }
    if (g_str_equal(property_name, "CanPlay")) {
      return g_variant_new_boolean(
          HasCommand(self->enabled_commands, MediaRemoteCommand::Play) ||
          HasCommand(self->enabled_commands, MediaRemoteCommand::TogglePlayPause));
    }
    if (g_str_equal(property_name, "CanPause")) {
      return g_variant_new_boolean(
          HasCommand(self->enabled_commands, MediaRemoteCommand::Pause) ||
          HasCommand(self->enabled_commands, MediaRemoteCommand::TogglePlayPause));
    }
    if (g_str_equal(property_name, "CanSeek")) {
      return g_variant_new_boolean(
          HasCommand(self->enabled_commands, MediaRemoteCommand::SeekTo) ||
          HasCommand(self->enabled_commands, MediaRemoteCommand::SeekForward) ||
          HasCommand(self->enabled_commands, MediaRemoteCommand::SeekBackward));
    }
    if (g_str_equal(property_name, "CanControl")) {
      return g_variant_new_boolean(TRUE);
    }
    return nullptr;
  }

  static gboolean OnPlayerSetProperty(GDBusConnection*,
                                      const gchar*,
                                      const gchar*,
                                      const gchar*,
                                      const gchar*,
                                      GVariant*,
                                      GError**,
                                      gpointer) {
    return TRUE;
  }

  bool RegisterDbusLocked() {
    if (connection && root_registration_id != 0 && player_registration_id != 0)
      return true;

    GError* error = nullptr;
    if (!connection) {
      connection = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
      if (!connection) {
        if (error) {
          NATIVEAPI_LOG_WARN("MediaSession",
                             "MPRIS2 session bus unavailable: " << error->message);
          g_error_free(error);
        }
        return false;
      }
    }

    if (!node_info) {
      node_info = g_dbus_node_info_new_for_xml(kMprisIntrospectionXml, &error);
      if (!node_info) {
        if (error) {
          NATIVEAPI_LOG_ERROR("MediaSession",
                              "MPRIS2 introspection XML error: " << error->message);
          g_error_free(error);
        }
        return false;
      }
    }

    static const GDBusInterfaceVTable root_vtable = {
        OnRootMethodCall,
        OnRootGetProperty,
        nullptr,
        {0},
    };
    static const GDBusInterfaceVTable player_vtable = {
        OnPlayerMethodCall,
        OnPlayerGetProperty,
        OnPlayerSetProperty,
        {0},
    };

    if (root_registration_id == 0) {
      root_registration_id = g_dbus_connection_register_object(
          connection, kMprisObjectPath, node_info->interfaces[0], &root_vtable, this, nullptr,
          &error);
      if (root_registration_id == 0) {
        if (error) {
          NATIVEAPI_LOG_ERROR("MediaSession",
                              "MPRIS2 register root interface failed: " << error->message);
          g_error_free(error);
        }
        return false;
      }
    }

    if (player_registration_id == 0) {
      player_registration_id = g_dbus_connection_register_object(
          connection, kMprisObjectPath, node_info->interfaces[1], &player_vtable, this, nullptr,
          &error);
      if (player_registration_id == 0) {
        if (error) {
          NATIVEAPI_LOG_ERROR("MediaSession",
                              "MPRIS2 register player interface failed: " << error->message);
          g_error_free(error);
        }
        UnregisterDbusLocked();
        return false;
      }
    }

    if (bus_name_id == 0) {
      const std::string bus_name = "org.mpris.MediaPlayer2." +
                                   media_session_internal::SanitizeMprisBusSuffix(AppIdentity()) +
                                   ".instance" +
                                   std::to_string(static_cast<long long>(getpid()));
      bus_name_id = g_bus_own_name_on_connection(
          connection, bus_name.c_str(), G_BUS_NAME_OWNER_FLAGS_NONE, nullptr, nullptr, nullptr,
          nullptr);
    }

    return true;
  }

  void UnregisterDbusLocked() {
    if (bus_name_id != 0) {
      g_bus_unown_name(bus_name_id);
      bus_name_id = 0;
    }
    if (connection) {
      if (player_registration_id != 0) {
        g_dbus_connection_unregister_object(connection, player_registration_id);
        player_registration_id = 0;
      }
      if (root_registration_id != 0) {
        g_dbus_connection_unregister_object(connection, root_registration_id);
        root_registration_id = 0;
      }
      g_object_unref(connection);
      connection = nullptr;
    }
    if (node_info) {
      g_dbus_node_info_unref(node_info);
      node_info = nullptr;
    }
  }
};

bool MediaSession::IsSupported() {
  return true;
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->owner_impl = this;
}

MediaSession::Impl::~Impl() {
  if (!platform)
    return;
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->active = false;
  platform->UnregisterDbusLocked();
  platform->RemoveArtworkFileLocked();
}

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata& metadata) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = metadata;
  platform->RefreshArtworkFileLocked();
  if (platform->active) {
    platform->EmitPropertiesChangedLocked();
  }
}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState state) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->playback_state = state;
  if (platform->active) {
    platform->EmitPropertiesChangedLocked();
  }
}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->playback_state;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return;
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (is_enabled) {
    platform->enabled_commands |= bit;
  } else {
    platform->enabled_commands &= ~bit;
  }
  if (platform->active) {
    platform->EmitPropertiesChangedLocked();
  }
}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand command) const {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return false;
  std::lock_guard<std::mutex> lock(platform->mutex);
  return (platform->enabled_commands & bit) != 0;
}

bool MediaSession::Impl::SetActive(bool is_active) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (is_active) {
    if (!platform->RegisterDbusLocked()) {
      platform->active = false;
      return false;
    }
    platform->active = true;
    platform->EmitPropertiesChangedLocked();
    return true;
  }
  platform->active = false;
  platform->UnregisterDbusLocked();
  return true;
}

bool MediaSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

void MediaSession::Impl::Clear() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = NowPlayingMetadata{};
  platform->playback_state = MediaPlaybackState::None;
  platform->active = false;
  platform->RemoveArtworkFileLocked();
  platform->UnregisterDbusLocked();
}

void MediaSession::Impl::StartListening() {}

void MediaSession::Impl::StopListening() {}

}  // namespace nativeapi
