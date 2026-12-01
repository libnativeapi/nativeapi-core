#pragma once

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#include "../single_instance_internal.h"

namespace nativeapi::detail {

class SingleInstancePosix {
 public:
  using SecondInstanceCallback =
      std::function<void(std::vector<std::string>, std::string)>;

  SingleInstancePosix() = default;
  ~SingleInstancePosix() { ReleaseLock(); }

  SingleInstancePosix(const SingleInstancePosix&) = delete;
  SingleInstancePosix& operator=(const SingleInstancePosix&) = delete;

  bool RequestLock(const std::string& identifier,
                   const std::vector<std::string>& arguments,
                   SecondInstanceCallback callback) {
    if (identifier.empty()) {
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (lock_fd_ >= 0) {
        return identifier_ == identifier;
      }
    }

    std::string lock_path;
    std::string sock_path;
    BuildPaths(identifier, lock_path, sock_path);

    int lock_fd = ::open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock_fd < 0) {
      return false;
    }

    if (::flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
      const int err = errno;
      ::close(lock_fd);
      if (err == EWOULDBLOCK || err == EAGAIN) {
        SendToPrimary(sock_path, arguments);
      }
      return false;
    }

    ::unlink(sock_path.c_str());

    int listen_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_fd < 0) {
      ::close(lock_fd);
      return false;
    }
    SetCloexec(listen_fd);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) {
      ::close(listen_fd);
      ::close(lock_fd);
      return false;
    }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);

    if (::bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(listen_fd, 8) != 0) {
      ::close(listen_fd);
      ::unlink(sock_path.c_str());
      ::close(lock_fd);
      return false;
    }
    ::chmod(sock_path.c_str(), 0600);

    int wake_fds[2] = {-1, -1};
    if (::pipe(wake_fds) != 0) {
      ::close(listen_fd);
      ::unlink(sock_path.c_str());
      ::close(lock_fd);
      return false;
    }
    SetCloexec(wake_fds[0]);
    SetCloexec(wake_fds[1]);
    SetNonBlocking(wake_fds[0]);
    SetNonBlocking(wake_fds[1]);

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (lock_fd_ >= 0) {
        const bool same = (identifier_ == identifier);
        ::close(wake_fds[0]);
        ::close(wake_fds[1]);
        ::close(listen_fd);
        ::close(lock_fd);
        return same;
      }
      lock_fd_ = lock_fd;
      listen_fd_ = listen_fd;
      wake_fds_[0] = wake_fds[0];
      wake_fds_[1] = wake_fds[1];
      identifier_ = identifier;
      sock_path_ = sock_path;
      callback_ = std::move(callback);
      listener_thread_ = std::thread([this] { ListenLoop(); });
    }
    return true;
  }

  bool HasLock() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lock_fd_ >= 0;
  }

  void ReleaseLock() {
    int wake_write = -1;
    int wake_read = -1;
    int listen_fd = -1;
    int lock_fd = -1;
    std::string sock_path;
    std::thread thread_to_join;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (lock_fd_ < 0) {
        return;
      }
      wake_read = wake_fds_[0];
      wake_write = wake_fds_[1];
      wake_fds_[0] = -1;
      wake_fds_[1] = -1;
      listen_fd = listen_fd_;
      listen_fd_ = -1;
      lock_fd = lock_fd_;
      lock_fd_ = -1;
      sock_path = std::move(sock_path_);
      identifier_.clear();
      callback_ = nullptr;
      thread_to_join = std::move(listener_thread_);
    }

    if (wake_write >= 0) {
      const char byte = 1;
      ssize_t ignored = ::write(wake_write, &byte, 1);
      (void)ignored;
    }
    if (thread_to_join.joinable()) {
      thread_to_join.join();
    }
    if (wake_read >= 0) {
      ::close(wake_read);
    }
    if (wake_write >= 0) {
      ::close(wake_write);
    }
    if (listen_fd >= 0) {
      ::close(listen_fd);
    }
    if (!sock_path.empty()) {
      ::unlink(sock_path.c_str());
    }
    if (lock_fd >= 0) {
      ::close(lock_fd);
    }
  }

 private:
  static void SetCloexec(int fd) {
    int flags = ::fcntl(fd, F_GETFD);
    if (flags >= 0) {
      ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
  }

  static void SetNonBlocking(int fd) {
    int flags = ::fcntl(fd, F_GETFL);
    if (flags >= 0) {
      ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
  }

  static std::string PickRuntimeDir() {
    auto usable = [](const char* dir) -> std::string {
      if (!dir || dir[0] == '\0') {
        return {};
      }
      std::string s(dir);
      while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
      }
      if (::access(s.c_str(), W_OK | X_OK) == 0) {
        return s;
      }
      return {};
    };
#if !defined(__APPLE__)
    if (auto dir = usable(std::getenv("XDG_RUNTIME_DIR")); !dir.empty()) {
      return dir;
    }
#endif
    if (auto dir = usable(std::getenv("TMPDIR")); !dir.empty()) {
      return dir;
    }
    return "/tmp";
  }

  static void BuildPaths(const std::string& identifier,
                         std::string& lock_path,
                         std::string& sock_path) {
    const std::string key = MakeSingleInstanceKey(identifier);
    const std::string uid = std::to_string(static_cast<unsigned long>(::getuid()));
    const std::string dir = PickRuntimeDir();
    sockaddr_un probe{};
    const size_t max_sun = sizeof(probe.sun_path) - 1;

    sock_path = dir + "/nasi-" + uid + "-" + key + ".sock";
    lock_path = dir + "/nasi-" + uid + "-" + key + ".lock";
    if (sock_path.size() > max_sun) {
      sock_path = "/tmp/nasi-" + uid + "-" + key + ".sock";
      lock_path = "/tmp/nasi-" + uid + "-" + key + ".lock";
    }
  }

  static std::string CurrentWorkingDirectoryUtf8() {
    char stack_buf[4096];
    if (::getcwd(stack_buf, sizeof(stack_buf))) {
      return std::string(stack_buf);
    }
    return {};
  }

  static void SendToPrimary(const std::string& sock_path,
                            const std::vector<std::string>& arguments) {
    std::vector<uint8_t> payload;
    if (!EncodeSingleInstancePayload(arguments, CurrentWorkingDirectoryUtf8(), payload)) {
      return;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) {
      return;
    }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    int fd = -1;
    while (std::chrono::steady_clock::now() < deadline) {
      fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd < 0) {
        return;
      }
      SetCloexec(fd);
#if defined(SO_NOSIGPIPE)
      int one = 1;
      ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
      if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
        break;
      }
      const int err = errno;
      ::close(fd);
      fd = -1;
      if (err == ENOENT || err == ECONNREFUSED || err == EAGAIN) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
      } else {
        break;
      }
    }
    if (fd < 0) {
      return;
    }

    size_t sent_total = 0;
    while (sent_total < payload.size()) {
      int flags = 0;
#if defined(MSG_NOSIGNAL)
      flags |= MSG_NOSIGNAL;
#endif
      ssize_t n = ::send(fd, payload.data() + sent_total, payload.size() - sent_total, flags);
      if (n <= 0) {
        if (n < 0 && errno == EINTR) {
          continue;
        }
        break;
      }
      sent_total += static_cast<size_t>(n);
    }
    ::close(fd);
  }

  void ListenLoop() {
    int listen_fd = -1;
    int wake_read = -1;
    SecondInstanceCallback callback;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      listen_fd = listen_fd_;
      wake_read = wake_fds_[0];
      callback = callback_;
    }

    while (listen_fd >= 0 && wake_read >= 0) {
      pollfd fds[2]{};
      fds[0].fd = wake_read;
      fds[0].events = POLLIN;
      fds[1].fd = listen_fd;
      fds[1].events = POLLIN;

      int ready = ::poll(fds, 2, -1);
      if (ready < 0) {
        if (errno == EINTR) {
          continue;
        }
        break;
      }
      if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
        break;
      }
      if (!(fds[1].revents & POLLIN)) {
        continue;
      }

      int client = ::accept(listen_fd, nullptr, nullptr);
      if (client < 0) {
        continue;
      }
      SetCloexec(client);
      timeval tv{};
      tv.tv_sec = 2;
      tv.tv_usec = 0;
      ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

      std::vector<uint8_t> data;
      uint8_t buffer[4096];
      while (data.size() < kSingleInstanceMaxPayloadBytes) {
        ssize_t n = ::recv(client, buffer, sizeof(buffer), 0);
        if (n < 0 && errno == EINTR) {
          continue;
        }
        if (n <= 0) {
          break;
        }
        const size_t remaining = kSingleInstanceMaxPayloadBytes - data.size();
        const size_t take = static_cast<size_t>(n) < remaining ? static_cast<size_t>(n) : remaining;
        data.insert(data.end(), buffer, buffer + take);
      }
      ::close(client);

      if (!data.empty() && callback) {
        std::vector<std::string> args;
        std::string cwd;
        if (DecodeSingleInstancePayload(data, args, cwd)) {
          callback(std::move(args), std::move(cwd));
        }
      }
    }
  }

  mutable std::mutex mutex_;
  int lock_fd_ = -1;
  int listen_fd_ = -1;
  int wake_fds_[2] = {-1, -1};
  std::string identifier_;
  std::string sock_path_;
  SecondInstanceCallback callback_;
  std::thread listener_thread_;
};

}  // namespace nativeapi::detail
