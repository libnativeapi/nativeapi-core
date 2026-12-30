#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"
#include "gtk_test_compat.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using nativeapi::Button;
using nativeapi::View;

int main(int argc, char** argv) {
  if (!GtkTestInit(&argc, &argv)) return 77;
  nativeapi::Application::GetInstance();
  auto window = std::make_shared<nativeapi::Window>();
  auto root = window->GetContentView();
  if (!root) return 1;
  int failures = 0;
  int count = 0;
  std::vector<std::string> titles = {"A", "longer label", u8"更长的标题", "B"};
  for (bool mounted : {false, true}) {
    for (bool framed : {false, true}) {
      auto reused = std::make_shared<Button>();
      if (framed) reused->SetFrame({12, 16, 210, 48});
      if (mounted) root->AddSubview(reused);
      for (int pass = 0; pass < 2; ++pass) {
        for (double size : {0., 13., 22., 0.}) {
          for (const auto& title : titles) {
            auto fresh = std::make_shared<Button>(title);
            if (mounted) root->AddSubview(fresh);
            reused->SetText(title);
            for (auto& button : {reused, fresh}) {
              button->SetFontFamily(std::nullopt);
              button->SetFontSize(size);
              button->SetFontWeight(400);
            }
            auto frame = reused->GetFrame();
            auto parent = reused->GetParent();
            auto visible = reused->IsVisible();
            auto focused = reused->IsFocused();
            auto actual = reused->GetIntrinsicSize();
            auto expected = fresh->GetIntrinsicSize();
            auto after = reused->GetFrame();
            ++count;
            if (actual.width != expected.width || actual.height != expected.height ||
                actual.width <= 0 || actual.height <= 0 ||
                frame.x != after.x || frame.y != after.y || frame.width != after.width ||
                frame.height != after.height || parent != reused->GetParent() ||
                visible != reused->IsVisible() || focused != reused->IsFocused()) {
              ++failures;
              std::cerr << "mounted=" << mounted << " framed=" << framed << " size=" << size
                        << " text=" << title << " got " << actual.width << "x" << actual.height
                        << " expected " << expected.width << "x" << expected.height << "\n";
            }
            if (mounted) root->RemoveSubview(fresh);
          }
        }
        std::reverse(titles.begin(), titles.end());
      }
      if (mounted) root->RemoveSubview(reused);
    }
  }
  std::cout << "GTK " << GTK_MAJOR_VERSION << " differences=" << failures << "/" << count << "\n";
  return failures > 0;
}
