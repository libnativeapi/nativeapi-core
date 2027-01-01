#include "../../audio_capturer_impl.h"

#include <dlfcn.h>
#include <gio/gio.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace nativeapi::detail {
namespace {
// Optional runtime dependency. Keep the GTK 3/4 build and consumers independent
// of PipeWire and JSON development packages.
struct Json {
  struct Value;
  void* library = dlopen("libjson-c.so.5", RTLD_NOW | RTLD_LOCAL);
  template <typename F>
  F Get(const char* symbol) const {
    return library ? reinterpret_cast<F>(dlsym(library, symbol)) : nullptr;
  }
  Value* (*parse)(const char*) = Get<decltype(parse)>("json_tokener_parse");
  int (*release)(Value*) = Get<decltype(release)>("json_object_put");
  int (*type)(const Value*) = Get<decltype(type)>("json_object_get_type");
  Value* (*field)(const Value*, const char*) = Get<decltype(field)>("json_object_object_get");
  const char* (*text)(Value*) = Get<decltype(text)>("json_object_get_string");
  size_t (*length)(const Value*) = Get<decltype(length)>("json_object_array_length");
  Value* (*at)(const Value*, size_t) = Get<decltype(at)>("json_object_array_get_idx");
  bool Ready() const { return parse && release && type && field && text && length && at; }
  Value* Member(Value* obj, const char* key) const {
    return obj && type(obj) == 4 ? field(obj, key) : nullptr;
  }
  size_t Count(Value* obj) const { return obj && type(obj) == 5 ? length(obj) : 0; }
  std::string String(Value* obj, const char* key) const {
    auto* value = Member(obj, key);
    const char* str = value ? text(value) : nullptr;
    return str ? str : "";
  }
};
const Json json;

struct Node {
  std::string serial, name, label, binary;
  uint32_t pid;
};

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::string Basename(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string ReadProcComm(uint32_t pid) {
  if (!pid)
    return {};
  std::ifstream file("/proc/" + std::to_string(pid) + "/comm");
  std::string line;
  if (!std::getline(file, line))
    return {};
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
    line.pop_back();
  return line;
}

bool MatchesApplicationIdentifier(const Node& node, const std::string& target_lower) {
  if (node.pid == 0 || target_lower.empty())
    return false;
  if (ToLowerAscii(node.name) == target_lower || ToLowerAscii(node.label) == target_lower)
    return true;
  if (!node.binary.empty()) {
    const std::string bin_lower = ToLowerAscii(node.binary);
    if (bin_lower == target_lower || ToLowerAscii(Basename(node.binary)) == target_lower)
      return true;
  }
  const std::string comm = ReadProcComm(node.pid);
  if (!comm.empty() && ToLowerAscii(comm) == target_lower)
    return true;
  return false;
}

std::vector<Node> Sources() {
  std::vector<Node> nodes;
  if (!json.Ready())
    return nodes;
  auto process = g_subprocess_new(static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                                G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                                  nullptr, "pw-dump", nullptr);
  if (!process)
    return nodes;
  gchar* dump = nullptr;
  bool ok = g_subprocess_communicate_utf8(process, nullptr, nullptr, &dump, nullptr, nullptr) &&
            g_subprocess_get_successful(process);
  g_object_unref(process);
  auto* root = ok && dump ? json.parse(dump) : nullptr;
  g_free(dump);
  std::unique_ptr<Json::Value, decltype(json.release)> owner(root, json.release);
  std::string sink;
  for (size_t i = 0; i < json.Count(root); ++i) {
    auto obj = json.at(root, i);
    auto metadata = json.Member(obj, "metadata");
    for (size_t j = 0; j < json.Count(metadata); ++j) {
      auto entry = json.at(metadata, j);
      if (json.String(entry, "key") == "default.audio.sink")
        sink = json.String(json.Member(entry, "value"), "name");
    }
  }
  for (size_t i = 0; i < json.Count(root); ++i) {
    auto obj = json.at(root, i);
    if (json.String(obj, "type") != "PipeWire:Interface:Node")
      continue;
    auto props = json.Member(json.Member(obj, "info"), "props");
    auto kind = json.String(props, "media.class");
    auto name = json.String(props, "node.name");
    auto serial = json.String(props, "object.serial");
    if (serial.empty() || serial == "0" ||
        serial.find_first_not_of("0123456789") != std::string::npos)
      continue;
    // Never use the default source (typically a microphone), even on lookup failure.
    if (kind == "Audio/Sink" && !sink.empty() && name == sink) {
      nodes.push_back({serial, name, "", "", 0});
    } else if (kind == "Stream/Output/Audio") {
      auto id = json.String(props, "application.process.id");
      guint64 pid = 0;
      if (!g_ascii_string_to_unsigned(id.c_str(), 10, 1, INT32_MAX, &pid, nullptr))
        continue;
      auto label = json.String(props, "application.name");
      auto binary = json.String(props, "application.process.binary");
      nodes.push_back(
          {serial, name, label.empty() ? name : label, binary, static_cast<uint32_t>(pid)});
    }
  }
  return nodes;
}

bool Available(const char* program) {
  gchar* path = g_find_program_in_path(program);
  if (!path)
    return false;
  g_free(path);
  return true;
}

struct CapabilityCache {
  std::mutex mutex;
  std::string path_env;
  bool tools_checked = false;
  bool tools_available = false;
  bool caps_valid = false;
  AudioCapabilities caps{};
  std::chrono::steady_clock::time_point caps_at{};
};

CapabilityCache& Cache() {
  static auto* cache = new CapabilityCache();
  return *cache;
}

std::string CurrentPathEnv() {
  const char* env = std::getenv("PATH");
  return env ? std::string(env) : std::string();
}

bool PipeWireToolsAvailable(const std::string& path_env) {
  auto& cache = Cache();
  {
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.tools_checked && cache.path_env == path_env) {
      return cache.tools_available;
    }
  }
  const bool available = json.Ready() && Available("pw-cat") && Available("pw-dump");
  {
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.path_env = path_env;
    cache.tools_available = available;
    cache.tools_checked = true;
    cache.caps_valid = false;
  }
  return available;
}

AudioCapabilities CapabilitiesFromNodes(const std::vector<Node>& nodes) {
  bool system = false;
  for (const auto& node : nodes)
    if (!node.pid)
      system = true;
  return {system, !nodes.empty(), false, static_cast<uint32_t>(getpid())};
}
}  // namespace

AudioCapabilities AudioBackend() {
  const std::string path_env = CurrentPathEnv();
  if (!PipeWireToolsAvailable(path_env))
    return {};

  constexpr auto kCapabilitiesTtl = std::chrono::seconds(2);
  const auto now = std::chrono::steady_clock::now();
  auto& cache = Cache();
  {
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.caps_valid && cache.path_env == path_env && (now - cache.caps_at) < kCapabilitiesTtl) {
      return cache.caps;
    }
  }

  const auto caps = CapabilitiesFromNodes(Sources());
  {
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.path_env = path_env;
    cache.caps = caps;
    cache.caps_at = std::chrono::steady_clock::now();
    cache.caps_valid = true;
  }
  return caps;
}

std::vector<AudioApplication> AudioApplications() {
  std::vector<AudioApplication> apps;
  const std::string path_env = CurrentPathEnv();
  if (!PipeWireToolsAvailable(path_env))
    return apps;
  auto nodes = Sources();
  {
    auto& cache = Cache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.path_env = path_env;
    cache.caps = CapabilitiesFromNodes(nodes);
    cache.caps_at = std::chrono::steady_clock::now();
    cache.caps_valid = true;
  }
  std::unordered_set<uint32_t> seen;
  for (const auto& node : nodes)
    if (node.pid && seen.insert(node.pid).second)
      apps.push_back({node.pid, node.name, node.label, nullptr, false});
  return apps;
}

std::string StreamAudio(const std::shared_ptr<AudioSession>& session,
                        const AudioStreamConfig& config) {
  const bool targeting_app = (config.pid != 0) || !config.application_identifier.empty();
  const std::string target_lower = ToLowerAscii(config.application_identifier);
  std::string target;
  for (const auto& node : Sources()) {
    if (!target_lower.empty()) {
      if (MatchesApplicationIdentifier(node, target_lower)) {
        target = node.serial;
        break;
      }
    } else if (node.pid == config.pid) {
      target = node.serial;
      break;
    }
  }
  if (target.empty())
    return "PipeWire playback source unavailable";
  const char* props =
      targeting_app
          ? "{ node.dont-reconnect = true node.dont-fallback = true }"
          : "{ stream.capture.sink = true node.dont-reconnect = true node.dont-fallback = true }";
  const std::string rate_str = std::to_string(config.sample_rate);
  const std::string channels_str = std::to_string(config.channel_count);
  auto process = g_subprocess_new(static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                                G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                                  nullptr, "pw-cat", "--record", "--target", target.c_str(),
                                  "--properties", props, "--rate", rate_str.c_str(), "--channels",
                                  channels_str.c_str(), "--format", "s16", "--latency", "20ms",
                                  "-", nullptr);
  if (!process)
    return "Could not start pw-cat";
  struct Cleanup {
    GSubprocess* process;
    ~Cleanup() {
      g_subprocess_force_exit(process);
      g_subprocess_wait(process, nullptr, nullptr);
      g_object_unref(process);
    }
  } cleanup{process};
  auto* stream = G_POLLABLE_INPUT_STREAM(g_subprocess_get_stdout_pipe(process));
  unsigned char buffer[8192];
  size_t used = 0;
  const size_t frame_bytes = static_cast<size_t>(config.channel_count) * sizeof(int16_t);
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (!session->Finished()) {
    GError* error = nullptr;
    auto size = g_pollable_input_stream_read_nonblocking(stream, buffer + used,
                                                         sizeof(buffer) - used, nullptr, &error);
    if (size <= 0) {
      bool wait = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK);
      g_clear_error(&error);
      if (!wait)
        return "PipeWire playback source closed";
      if (std::chrono::steady_clock::now() >= deadline)
        return "PipeWire source stopped delivering audio";
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      continue;
    }
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    used += size;
    const size_t aligned = used - (used % frame_bytes);
    session->Samples(buffer, aligned);
    std::memmove(buffer, buffer + aligned, used - aligned);
    used -= aligned;
  }
  return {};
}
}  // namespace nativeapi::detail
