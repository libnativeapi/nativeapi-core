#pragma once

#include <arkui/styled_string.h>
#include <native_drawing/drawing_text_typography.h>
#include "view_tests.h"

namespace nativeapi::tests {

// Mount actual Text nodes first, then sample ArkUI after the next layout pass.
inline napi_value RunTextMetrics(napi_env env, napi_callback_info info) {
  napi_value arg = nullptr, result = nullptr;
  size_t argc = 1;
  bool inspect = false;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, nullptr);
  if (argc) napi_get_value_bool(env, arg, &inspect);
  const auto window = WindowManager::GetInstance().GetCurrent();
  auto root = window ? window->GetContentView() : nullptr;
  bool ok = root != nullptr;
  constexpr TextTruncationMode modes[] = {TextTruncationMode::None, TextTruncationMode::Head,
                                          TextTruncationMode::Middle, TextTruncationMode::Tail};
  if (root && !inspect) {
    root->ClearSubviews();
    root->SetLayout(ViewLayout::Absolute);
    for (int i = 0; i < 4; ++i) {
      auto label = std::make_shared<Label>(i == 0 ? "First line\nSecond line"
                                                  : "HEAD 0123456789 abcdefghijklmnopqrstuvwxyz TAIL");
      label->SetFrame({12, 12.0 + i * 54, 124, 48});
      label->SetFontSize(13);
      label->SetLineLimit(i == 0 ? 2 : 1);
      if (i == 2) label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
      if (i == 3) label->SetTextVerticalAlignment(TextVerticalAlignment::Bottom);
      label->SetTruncationMode(modes[i]);
      root->AddSubview(label);
    }
  } else if (root) {
    const double scale = ohos::WindowScale(ohos::FindWindowState(window->GetNativeObject()));
    const auto font = View::MeasureFontMetrics({"", 13, 400, false});
    ok = font.valid && font.ascent > 0 && font.line_height > 0 && scale > 0 &&
         root->GetSubviewCount() == 4;
    for (int i = 0; i < 4 && i < static_cast<int>(root->GetSubviewCount()); ++i) {
      auto label = std::dynamic_pointer_cast<Label>(root->GetSubviewAt(i));
      auto node = label ? static_cast<ArkUI_NodeHandle>(label->GetNativeObject()) : nullptr;
      auto* item = node ? ohos::NodeApi()->getAttribute(node, NODE_TEXT_LAYOUT_MANAGER) : nullptr;
      auto* layout = item ? static_cast<ArkUI_TextLayoutManager*>(item->object) : nullptr;
      int32_t count = 0;
      OH_Drawing_LineMetrics first{}, last{};
      bool read = layout && OH_ArkUI_TextLayoutManager_GetLineCount(layout, &count) == 0 &&
                  count > 0 && OH_ArkUI_TextLayoutManager_GetLineMetrics(layout, 0, &first) == 0 &&
                  OH_ArkUI_TextLayoutManager_GetLineMetrics(layout, count - 1, &last) == 0;
      if (layout) OH_ArkUI_TextLayoutManager_Dispose(layout);
      if (!read || scale <= 0) {
        ok = false;
        continue;
      }
      const auto measured = label->GetTextLayoutMetrics();
      double top = (first.y + first.ascender) / scale;
      double bottom = (last.y + last.ascender) / scale;
      const bool matches = measured.valid && measured.line_count == count &&
                           count == (i == 0 ? 2 : 1) && ViewTests::Actual(label) &&
                           ViewTests::Near(measured.first_baseline, top) &&
                           ViewTests::Near(measured.last_baseline, bottom) &&
                           bottom + last.descender / scale <= label->GetFrame().height + 1;
      ok = ok && matches;
      OH_LOG_Print(LOG_APP, LOG_INFO, 1, "nativeapi-text",
                   "case=%{public}d lines=%{public}d/%{public}d first=%{public}f/%{public}f "
                   "last=%{public}f/%{public}f scale=%{public}f",
                   i, measured.line_count, count, measured.first_baseline, top,
                   measured.last_baseline, bottom, scale);
    }
  }
  napi_get_boolean(env, ok, &result);
  return result;
}
}  // namespace nativeapi::tests
