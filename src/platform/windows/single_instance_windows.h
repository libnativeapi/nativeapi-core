#pragma once

// clang-format off
#include <windows.h>
// clang-format on

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../single_instance_internal.h"
#include "string_utils_windows.h"

namespace nativeapi::detail {

class SingleInstanceWindows {
 public:
  using SecondInstanceCallback =
      std::function<void(std::vector<std::string>, std::string)>;

  SingleInstanceWindows() = default;
  ~SingleInstanceWindows() { ReleaseLock(); }

  SingleInstanceWindows(const SingleInstanceWindows&) = delete;
  SingleInstanceWindows& operator=(const SingleInstanceWindows&) = delete;

  bool RequestLock(const std::string& identifier,
                   const std::vector<std::string>& arguments,
                   SecondInstanceCallback callback) {
    if (identifier.empty()) {
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (mutex_handle_) {
        return identifier_ == identifier;
      }
    }

    const std::string key = MakeSingleInstanceKey(identifier);
    const std::wstring wkey = StringToWString(key);
    const std::wstring mutex_name = L"Local\\NativeAPISingleInstance_" + wkey;
    const std::wstring pipe_name = L"\\\\.\\pipe\\NativeAPISingleInstance_" + wkey;

    HANDLE hmutex = CreateMutexW(nullptr, FALSE, mutex_name.c_str());
    if (!hmutex) {
      return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
      CloseHandle(hmutex);
      // Grant the existing primary instance permission to focus its window.
      AllowSetForegroundWindow(ASFW_ANY);
      SendToPrimary(pipe_name, arguments);
      return false;
    }

    HANDLE stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_event) {
      CloseHandle(hmutex);
      return false;
    }

    HANDLE first_pipe = CreateServerPipe(pipe_name);
    if (first_pipe == INVALID_HANDLE_VALUE) {
      CloseHandle(stop_event);
      CloseHandle(hmutex);
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (mutex_handle_) {
        const bool same = (identifier_ == identifier);
        CloseHandle(first_pipe);
        CloseHandle(stop_event);
        CloseHandle(hmutex);
        return same;
      }
      mutex_handle_ = hmutex;
      stop_event_ = stop_event;
      identifier_ = identifier;
      pipe_name_ = pipe_name;
      callback_ = std::move(callback);
      listener_thread_ = std::thread(
          [this, first_pipe] { ListenLoop(first_pipe); });
    }
    return true;
  }

  bool HasLock() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return mutex_handle_ != nullptr;
  }

  void ReleaseLock() {
    HANDLE stop_event = nullptr;
    HANDLE hmutex = nullptr;
    std::thread thread_to_join;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!mutex_handle_) {
        return;
      }
      stop_event = stop_event_;
      stop_event_ = nullptr;
      hmutex = mutex_handle_;
      mutex_handle_ = nullptr;
      identifier_.clear();
      pipe_name_.clear();
      callback_ = nullptr;
      thread_to_join = std::move(listener_thread_);
    }

    if (stop_event) {
      SetEvent(stop_event);
    }
    if (thread_to_join.joinable()) {
      thread_to_join.join();
    }
    if (stop_event) {
      CloseHandle(stop_event);
    }
    if (hmutex) {
      CloseHandle(hmutex);
    }
  }

 private:
  static std::string CurrentWorkingDirectoryUtf8() {
    DWORD needed = GetCurrentDirectoryW(0, nullptr);
    if (needed == 0) {
      return {};
    }
    std::wstring buf(needed, L'\0');
    DWORD written = GetCurrentDirectoryW(needed, buf.data());
    if (written == 0 || written >= needed) {
      return {};
    }
    buf.resize(written);
    return WStringToString(buf);
  }

  static HANDLE CreateServerPipe(const std::wstring& pipe_name) {
    return CreateNamedPipeW(
        pipe_name.c_str(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        PIPE_UNLIMITED_INSTANCES,
        0,
        65536,
        0,
        nullptr);
  }

  static void SendToPrimary(const std::wstring& pipe_name,
                            const std::vector<std::string>& arguments) {
    std::vector<uint8_t> payload;
    if (!EncodeSingleInstancePayload(arguments, CurrentWorkingDirectoryUtf8(), payload)) {
      return;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    while (std::chrono::steady_clock::now() < deadline) {
      pipe = CreateFileW(pipe_name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      if (pipe != INVALID_HANDLE_VALUE) {
        break;
      }
      const DWORD err = GetLastError();
      if (err == ERROR_PIPE_BUSY) {
        WaitNamedPipeW(pipe_name.c_str(), 100);
      } else if (err == ERROR_FILE_NOT_FOUND) {
        Sleep(25);
      } else {
        break;
      }
    }
    if (pipe == INVALID_HANDLE_VALUE) {
      return;
    }

    size_t written_total = 0;
    while (written_total < payload.size()) {
      DWORD written = 0;
      const DWORD chunk = static_cast<DWORD>(payload.size() - written_total);
      if (!WriteFile(pipe, payload.data() + written_total, chunk, &written, nullptr) ||
          written == 0) {
        break;
      }
      written_total += written;
    }
    FlushFileBuffers(pipe);
    CloseHandle(pipe);
  }

  bool WaitForOverlapped(HANDLE pipe, HANDLE io_event, HANDLE stop_event, OVERLAPPED& ov,
                         DWORD timeout_ms, DWORD& bytes_out) {
    HANDLE handles[2] = {stop_event, io_event};
    const DWORD wait = WaitForMultipleObjects(2, handles, FALSE, timeout_ms);
    if (wait == WAIT_OBJECT_0 + 1) {
      return GetOverlappedResult(pipe, &ov, &bytes_out, FALSE) != FALSE;
    }
    CancelIoEx(pipe, &ov);
    DWORD ignored = 0;
    GetOverlappedResult(pipe, &ov, &ignored, TRUE);
    return false;
  }

  void ListenLoop(HANDLE pipe) {
    HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!io_event) {
      CloseHandle(pipe);
      return;
    }

    HANDLE stop_event = nullptr;
    std::wstring pipe_name;
    SecondInstanceCallback callback;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stop_event = stop_event_;
      pipe_name = pipe_name_;
      callback = callback_;
    }

    while (pipe != INVALID_HANDLE_VALUE) {
      ResetEvent(io_event);
      OVERLAPPED ov{};
      ov.hEvent = io_event;

      bool connected = false;
      if (ConnectNamedPipe(pipe, &ov)) {
        connected = true;
      } else {
        const DWORD err = GetLastError();
        if (err == ERROR_PIPE_CONNECTED) {
          connected = true;
        } else if (err == ERROR_IO_PENDING) {
          DWORD ignored = 0;
          connected = WaitForOverlapped(pipe, io_event, stop_event, ov, INFINITE, ignored);
        }
      }

      if (!connected) {
        if (WaitForSingleObject(stop_event, 0) == WAIT_OBJECT_0) {
          break;
        }
        CloseHandle(pipe);
        pipe = CreateServerPipe(pipe_name);
        continue;
      }

      std::vector<uint8_t> data;
      uint8_t buffer[4096];
      while (data.size() < kSingleInstanceMaxPayloadBytes) {
        ResetEvent(io_event);
        OVERLAPPED read_ov{};
        read_ov.hEvent = io_event;
        DWORD bytes_read = 0;
        const BOOL ok = ReadFile(pipe, buffer, sizeof(buffer), &bytes_read, &read_ov);
        if (!ok) {
          const DWORD err = GetLastError();
          if (err == ERROR_IO_PENDING) {
            if (!WaitForOverlapped(pipe, io_event, stop_event, read_ov, 2000, bytes_read)) {
              break;
            }
          } else {
            break;
          }
        }
        if (bytes_read == 0) {
          break;
        }
        const size_t remaining = kSingleInstanceMaxPayloadBytes - data.size();
        const size_t take = bytes_read < remaining ? bytes_read : remaining;
        data.insert(data.end(), buffer, buffer + take);
      }

      DisconnectNamedPipe(pipe);

      if (!data.empty() && callback) {
        std::vector<std::string> args;
        std::string cwd;
        if (DecodeSingleInstancePayload(data, args, cwd)) {
          callback(std::move(args), std::move(cwd));
        }
      }

      if (WaitForSingleObject(stop_event, 0) == WAIT_OBJECT_0) {
        break;
      }
    }

    if (pipe != INVALID_HANDLE_VALUE) {
      CloseHandle(pipe);
    }
    CloseHandle(io_event);
  }

  mutable std::mutex mutex_;
  HANDLE mutex_handle_ = nullptr;
  HANDLE stop_event_ = nullptr;
  std::string identifier_;
  std::wstring pipe_name_;
  SecondInstanceCallback callback_;
  std::thread listener_thread_;
};

}  // namespace nativeapi::detail
