#pragma once

#include <string_view>

#include <imgui.h>

namespace lh::ui {

inline constexpr float kTitleSize = 26.f;
inline constexpr float kLargeSize = 39.f;

// One per ImGui context. ImGui also uses the active face at title sizes.
class AppFonts {
 public:
  // Poll the shared language setting and select the default font before ImGui::NewFrame().
  void Apply();
  ImFont* Get(std::string_view language, float scale);

 private:
  ImFont* bitmap_[3]{};
  ImFont* vector_[3]{};
};

}  // namespace lh::ui
