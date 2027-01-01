#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace nativeapi {
namespace {

bool SetCloseOnExec(int fd) {
  const int flags = ::fcntl(fd, F_GETFD);
  if (flags < 0) {
    return false;
  }
  return ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
}

bool VerifyPrivateRegularFile(int fd) {
  struct stat st {};
  while (::fstat(fd, &st) != 0) {
    if (errno == EINTR) {
      continue;
    }
    return false;
  }
  return S_ISREG(st.st_mode) && (st.st_mode & 07777) == (S_IRUSR | S_IWUSR);
}

bool WriteAllPosix(int fd, const char* data, size_t size) {
  size_t written_total = 0;
  while (written_total < size) {
    const ssize_t n = ::write(fd, data + written_total, size - written_total);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (n == 0) {
      return false;
    }
    written_total += static_cast<size_t>(n);
  }
  return true;
}

bool FsyncRetry(int fd) {
  while (::fsync(fd) != 0) {
    if (errno == EINTR) {
      continue;
    }
    return false;
  }
  return true;
}

bool FchmodPrivateRetry(int fd) {
  while (::fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
    if (errno == EINTR) {
      continue;
    }
    return false;
  }
  return true;
}

void BestEffortSyncDirectory(const std::string& dir_path) {
  int flags = O_RDONLY;
#ifdef O_DIRECTORY
  flags |= O_DIRECTORY;
#endif
#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif
  const int dir_fd = ::open(dir_path.c_str(), flags);
  if (dir_fd < 0) {
    return;
  }
  (void)FsyncRetry(dir_fd);
  ::close(dir_fd);
}

}  // namespace

bool FileManager::WritePrivateFileAtomically(const std::string& path,
                                             const std::string& text) const {
  if (path.empty() || path.back() == '/') {
    return false;
  }

  std::string dir;
  std::string base;
  const size_t slash = path.rfind('/');
  if (slash == std::string::npos) {
    dir = ".";
    base = path;
  } else if (slash == 0) {
    dir = "/";
    base = path.substr(1);
  } else {
    dir = path.substr(0, slash);
    base = path.substr(slash + 1);
  }

  if (base.empty() || base == "." || base == "..") {
    return false;
  }

  const std::string dir_prefix = (dir == "/") ? "/" : (dir + "/");
  std::string tmp_path = dir_prefix + ".na.tmp.XXXXXX";
  const int fd = ::mkstemp(tmp_path.data());
  if (fd < 0) {
    return false;
  }

  struct CleanupGuard {
    int fd = -1;
    std::string path;
    bool committed = false;
    ~CleanupGuard() {
      if (fd >= 0) {
        ::close(fd);
      }
      if (!committed && !path.empty()) {
        ::unlink(path.c_str());
      }
    }
  } guard{fd, tmp_path, false};

  if (!SetCloseOnExec(guard.fd)) {
    return false;
  }

  if (!FchmodPrivateRetry(guard.fd) || !VerifyPrivateRegularFile(guard.fd)) {
    return false;
  }

  if (!WriteAllPosix(guard.fd, text.data(), text.size())) {
    return false;
  }

  if (!FsyncRetry(guard.fd)) {
    return false;
  }

  const int fd_to_close = guard.fd;
  guard.fd = -1;
  if (::close(fd_to_close) != 0) {
    return false;
  }

  if (::rename(guard.path.c_str(), path.c_str()) != 0) {
    return false;
  }

  guard.committed = true;
  BestEffortSyncDirectory(dir);
  return true;
}

}  // namespace nativeapi
