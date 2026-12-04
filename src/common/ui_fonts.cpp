#include "common/ui_fonts.hpp"

#include <cmath>
#include <cstdio>

#include "common/i18n.hpp"
#include "common/ui_name_fonts.hpp"
#include "fusion_pixel.hpp"

namespace lh::ui {
namespace {

// The first two entries correspond to the files in kFusionPixel.
enum Face { SimplifiedChinese, Japanese, Other };

void MergeFusionPixel(ImFontAtlas& atlas, Face face) {
  const auto& file = embedded::kFusionPixel[face == Japanese ? Japanese : SimplifiedChinese];
  ImFontConfig cfg;
  cfg.MergeMode = true;
  cfg.PixelSnapH = true;
  cfg.OversampleH = cfg.OversampleV = 1;
  cfg.FontDataOwnedByAtlas = false;  // The embedded bytes live for the entire process.
  std::snprintf(cfg.Name, sizeof(cfg.Name), "%s", file.name);
  atlas.AddFontFromMemoryTTF(const_cast<unsigned char*>(file.data), static_cast<int>(file.size), 12.f, &cfg);
}

}  // namespace

ImFont* AppFonts::Get(std::string_view language, float scale) {
  const Face face = language == "ja" ? Japanese : language == "zh-Hans" ? SimplifiedChinese : Other;
  const bool integerScale = std::fabs(scale - std::round(scale)) < 0.01f;
  ImFont*& font = (integerScale ? bitmap_ : vector_)[face];
  if (font) return font;

  ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
  ImFontConfig base;
  base.SizePixels = 13.f;
  base.PixelSnapH = true;
  if (integerScale) {
    base.OversampleH = base.OversampleV = 1;
    font = atlas.AddFontDefaultBitmap(&base);
  } else {
    font = atlas.AddFontDefaultVector(&base);
  }

  // ImGui takes the first font containing each glyph. Keep system fonts for names outside the UI subsets.
  if (face != Other) MergeFusionPixel(atlas, face);
  MergeTrackerNameFonts(atlas);
  // The picker can display both native language names even on machines without a system CJK font.
  if (face == Other) MergeFusionPixel(atlas, face);
  return font;
}

void AppFonts::Apply() {
  i18n::Poll();  // Apply language changes from this app and other running apps before ImGui binds its font.
  ImGui::GetIO().FontDefault = Get(i18n::Language(), ImGui::GetStyle().FontScaleMain);
}

}  // namespace lh::ui
