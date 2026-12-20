#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
#include "../src/platform/wasi/file_dialog_wasi.h"
#include "nativeapi.h"

#define CHECK(expr)                          \
  do {                                       \
    if (!(expr)) {                           \
      std::cerr << "Failed: " #expr << '\n'; \
      return 1;                              \
    }                                        \
  } while (0)

namespace {

struct RecordedOpen {
  uint64_t id = 0;
  bool multiple = false;
  std::string accept;
};

std::vector<RecordedOpen> g_opens;
std::vector<uint64_t> g_cancels;
bool g_accept_open = true;

bool MockOpen(uint64_t request_id, bool multiple, const char* accept_csv, size_t accept_length) {
  g_opens.push_back({request_id, multiple, std::string(accept_csv, accept_length)});
  return g_accept_open;
}

void MockCancel(uint64_t request_id) {
  g_cancels.push_back(request_id);
}

}  // namespace

int main() {
  using namespace nativeapi;

  // 1. Plain WASI (no browser host attached): unsupported.
  CHECK(!FileDialog::IsSupported());
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    int calls = 0;
    bool accepted = true;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetResult() == FileDialogResult::Unsupported);
    CHECK(dialog.GetPaths().empty());
    CHECK(dialog.GetSelectedFileCount() == 0);
  }

  // 2. Attach browser host.
  CHECK(!wasi::AttachFileDialogHost(nullptr));
  CHECK(wasi::AttachFileDialogHost(MockOpen, MockCancel));
  CHECK(!wasi::AttachFileDialogHost(MockOpen, MockCancel));
  CHECK(FileDialog::IsSupported());

  // 3. Single file selection with extension filter; no fake local paths.
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    CHECK(dialog.SetFileTypes({".txt", ".md"}));
    int calls = 0;
    bool accepted = false;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 1);
    CHECK(!g_opens[0].multiple && g_opens[0].accept == ".txt,.md");
    CHECK(calls == 0 && dialog.GetResult() == FileDialogResult::None);
    CHECK(!dialog.SetFileTypes({".png"}));

    // Re-entrant OpenAsync while pending fails cleanly without disturbing active pick.
    int reentry_calls = 0;
    bool reentry_ok = true;
    dialog.OpenAsync([&](bool ok) {
      ++reentry_calls;
      reentry_ok = ok;
    });
    CHECK(reentry_calls == 1 && !reentry_ok && g_opens.size() == 1);

    const std::string name = "notes.txt";
    const std::string mime = "text/plain";
    const std::string data = "aGVsbG8=";
    wasi::AddFileDialogSelection(g_opens[0].id, name.data(), name.size(), mime.data(), mime.size(),
                                 data.data(), data.size());
    wasi::CompleteFileDialog(g_opens[0].id, FileDialogResult::Accepted, nullptr, 0);

    CHECK(calls == 1 && accepted);
    CHECK(dialog.GetResult() == FileDialogResult::Accepted);
    CHECK(dialog.GetPaths().empty());
    CHECK(dialog.GetSelectedFileCount() == 1);
    CHECK(dialog.GetSelectedFileName(0) == "notes.txt");
    CHECK(dialog.GetSelectedFileMimeType(0) == "text/plain");
    CHECK(dialog.GetSelectedFileDataBase64(0) == "aGVsbG8=");
    CHECK(dialog.GetSelectedFileName(1).empty());

    // Explicit cleanup releases buffered file data.
    dialog.ClearSelectedFiles();
    CHECK(dialog.GetSelectedFileCount() == 0);
    CHECK(dialog.GetSelectedFileName(0).empty());
    CHECK(dialog.GetSelectedFileDataBase64(0).empty());
  }

  // 4. Multi-file selection with wildcard filter.
  {
    FileDialog dialog(FileDialogMode::OpenFiles);
    CHECK(dialog.SetFileTypes({"*"}));
    int calls = 0;
    bool accepted = false;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 2);
    CHECK(g_opens[1].multiple && g_opens[1].accept.empty());

    wasi::AddFileDialogSelection(g_opens[1].id, "a.png", 5, "image/png", 9, "AA==", 4);
    wasi::AddFileDialogSelection(g_opens[1].id, "b.jpg", 5, "image/jpeg", 10, "BB==", 4);
    wasi::CompleteFileDialog(g_opens[1].id, FileDialogResult::Accepted, nullptr, 0);

    CHECK(calls == 1 && accepted);
    CHECK(dialog.GetPaths().empty());
    CHECK(dialog.GetSelectedFileCount() == 2);
    CHECK(dialog.GetSelectedFileName(0) == "a.png");
    CHECK(dialog.GetSelectedFileName(1) == "b.jpg");
  }

  // 5. User cancellation.
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    int calls = 0;
    bool accepted = true;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 3);
    wasi::CompleteFileDialog(g_opens[2].id, FileDialogResult::Cancelled, nullptr, 0);
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetResult() == FileDialogResult::Cancelled);
    CHECK(dialog.GetSelectedFileCount() == 0);
  }

  // 6. Permission denied.
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    int calls = 0;
    bool accepted = true;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 4);
    const std::string err = "NotAllowedError";
    wasi::CompleteFileDialog(g_opens[3].id, FileDialogResult::PermissionDenied, err.data(),
                             err.size());
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetResult() == FileDialogResult::PermissionDenied);
    CHECK(dialog.GetLastError() == "NotAllowedError");
  }

  // 7. Programmatic Close cancels active pick.
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    int calls = 0;
    bool accepted = true;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 5);
    CHECK(dialog.Close());
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetResult() == FileDialogResult::Cancelled);
    CHECK(g_cancels.size() == 1 && g_cancels[0] == g_opens[4].id);
  }

  // 8. Unsupported modes (SaveFile and SelectFolder) report Unsupported without calling host.
  {
    const size_t before = g_opens.size();
    for (auto mode : {FileDialogMode::SaveFile, FileDialogMode::SelectFolder}) {
      FileDialog dialog(mode);
      int calls = 0;
      bool accepted = true;
      dialog.OpenAsync([&](bool ok) {
        ++calls;
        accepted = ok;
      });
      CHECK(calls == 1 && !accepted);
      CHECK(dialog.GetResult() == FileDialogResult::Unsupported);
    }
    CHECK(g_opens.size() == before);
  }

  // 9. Detach host interrupts in-flight pick cleanly and ignores late completions.
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    int calls = 0;
    bool accepted = true;
    dialog.OpenAsync([&](bool ok) {
      ++calls;
      accepted = ok;
    });
    CHECK(g_opens.size() == 6);
    const uint64_t pending_id = g_opens[5].id;

    wasi::DetachFileDialogHost();
    CHECK(!FileDialog::IsSupported());
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetResult() == FileDialogResult::Failed);

    wasi::CompleteFileDialog(pending_id, FileDialogResult::Accepted, nullptr, 0);
    CHECK(calls == 1 && !accepted);
    CHECK(dialog.GetSelectedFileCount() == 0);
  }

  return 0;
}
