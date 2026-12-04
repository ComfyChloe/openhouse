#include <gtest/gtest.h>

#include "common/ui_fonts.hpp"

namespace {

class UiFonts : public ::testing::Test {
 protected:
  void SetUp() override {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  }

  void TearDown() override { ImGui::DestroyContext(); }

  lh::ui::AppFonts fonts;
};

TEST_F(UiFonts, SwitchesRegionalGlyphsAndReusesFacesAtTitleSizes) {
  ImFont* chinese = fonts.Get("zh-Hans", 1.f);
  ImFont* japanese = fonts.Get("ja", 1.f);
  EXPECT_NE(chinese, japanese);
  EXPECT_EQ(chinese, fonts.Get("zh-Hans", 2.f));
  ImGui::GetIO().FontDefault = chinese;
  ImGui::NewFrame();
  for (ImFont* face : {chinese, japanese, chinese}) {
    for (float size : {13.f, lh::ui::kTitleSize, lh::ui::kLargeSize}) {
      ImGui::PushFont(face, size);
      const auto* han = ImGui::GetFontBaked()->FindGlyphNoFallback(0x5668);  // Regional forms of 器.
      const auto* latin = ImGui::GetFontBaked()->FindGlyphNoFallback('A');
      EXPECT_NE(han, nullptr);
      EXPECT_NE(latin, nullptr);
      if (han) {
        EXPECT_STREQ(face->Sources[han->SourceIdx]->Name,
                     face == japanese ? "OpenHousePixel-ja.ttf" : "OpenHousePixel-zh-Hans.ttf");
        EXPECT_FLOAT_EQ(han->AdvanceX, size * 12.f / 13.f);
      }
      if (latin) EXPECT_EQ(static_cast<unsigned>(latin->SourceIdx), 0u);
      ImGui::PopFont();
    }
  }
  ImGui::EndFrame();
}

TEST_F(UiFonts, KeepsTheFractionalFaceAndLanguagePickerFallback) {
  ImFont* english = fonts.Get("en", 1.5f);
  ImFont* japanese = fonts.Get("ja", 1.5f);
  EXPECT_NE(english, japanese);
  EXPECT_EQ(english, fonts.Get("tr", 1.25f));
  EXPECT_STREQ(english->Sources[0]->Name, "ProggyForever.ttf");
  EXPECT_STREQ(japanese->Sources[1]->Name, "OpenHousePixel-ja.ttf");
  EXPECT_STREQ(english->Sources.back()->Name, "OpenHousePixel-zh-Hans.ttf");
  ImGui::GetIO().FontDefault = english;
  ImGui::NewFrame();
  for (ImWchar cp : {0x7b80, 0x4f53, 0x4e2d, 0x6587, 0x65e5, 0x672c, 0x8a9e})
    EXPECT_NE(ImGui::GetFontBaked()->FindGlyphNoFallback(cp), nullptr);
  ImGui::EndFrame();
}

}  // namespace
