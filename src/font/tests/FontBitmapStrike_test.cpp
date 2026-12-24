// A bitmap font (colour emoji) is scaled by its strike's em, as its glyphs are drawn for that em: at a font size equal
// to the strike's ppem its glyphs are not scaled at all. Scaling by the strike's height (ascender to descender) drew
// them about 15% smaller than the text around them.
#include "TestsInterface.h"
#include "TestsShell.h"
#include "font/harfbuzz/FontEngineInterfaceHarfBuzz.h"
#include <ui/base/FileInterface.h>
#include <ui/base/FontMetrics.h>
#include <ui/core/Core.h>
#include <ui/font/FontEngineInterface.h>
#include <Shell.h>
#include <doctest.h>
#include <cstdio>

using namespace ui;

namespace {

// HarfBuzz's own test subset of Noto Color Emoji: one strike, 109 px em, 128 px from ascender (101) to descender (-27).
const String kColourEmoji = UI_HARFBUZZ_TEST_FONTS_DIR "/NotoColorEmoji.subset.ttf";
constexpr int kStrikePpem = 109;
constexpr float kStrikeAscender = 101.f;

Vector<byte> ReadFile(const String& path) {
  Vector<byte> bytes;
  if (FILE* file = std::fopen(path.c_str(), "rb")) {
    byte buffer[4096];
    for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
      bytes.insert(bytes.end(), buffer, buffer + n);
    std::fclose(file);
  }
  return bytes;
}

// The face's ascent at `size`, from the engine in use.
float AscentAt(int size) {
  FontEngineInterface* engine = GetFontEngineInterface();
  const FontFaceHandle handle =
      engine->GetFontFaceHandle("colour", Style::FontStyle::Normal, Style::FontWeight::Normal, size);
  REQUIRE(handle);
  return engine->GetFontMetrics(handle).ascent;
}

void CheckStrikeScale() {
  // At the strike's own em: drawn as the font has it.
  CHECK(AscentAt(kStrikePpem) == doctest::Approx(kStrikeAscender).epsilon(0.02));
  // At about half of it: half as large.
  CHECK(AscentAt(54) == doctest::Approx(kStrikeAscender * 54.f / kStrikePpem).epsilon(0.03));
}

} // namespace

TEST_CASE("font.default.a_bitmap_strike_scales_by_its_em") {
  REQUIRE(TestsShell::GetContext());
  static const Vector<byte> data = ReadFile(kColourEmoji);
  REQUIRE_FALSE(data.empty());
  REQUIRE(LoadFontFace({data.data(), data.size()}, "colour", Style::FontStyle::Normal, Style::FontWeight::Normal));
  CheckStrikeScale();
  TestsShell::ShutdownShell();
}

TEST_CASE("font.harfbuzz.a_bitmap_strike_scales_by_its_em") {
  TestsShell::ShutdownShell();
  REQUIRE(Shell::Initialize());
  SetSystemInterface(TestsShell::GetTestsSystemInterface());
  SetRenderInterface(TestsShell::GetTestsRenderInterface());
  FontEngineInterfaceHarfBuzz engine;
  SetFontEngineInterface(&engine);
  REQUIRE(Initialise());
  {
    static const Vector<byte> data = ReadFile(kColourEmoji);
    REQUIRE_FALSE(data.empty());
    REQUIRE(LoadFontFace({data.data(), data.size()}, "colour", Style::FontStyle::Normal, Style::FontWeight::Normal));
    CheckStrikeScale();
  }
  Shutdown();
  Shell::Shutdown();
}
