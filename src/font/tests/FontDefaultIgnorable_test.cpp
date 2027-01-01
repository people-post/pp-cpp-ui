#include "TestsInterface.h"
#include "TestsShell.h"
#include "font/default/FontEngineInterfaceDefault.h"
#include "font/harfbuzz/FontEngineInterfaceHarfBuzz.h"
#include <ui/core/Core.h>
#include <ui/font/TextShapingContext.h>
#include <Shell.h>
#include <doctest.h>

using namespace ui;

namespace {

// One font engine for one test case, outside the shared tests shell. Lato has Latin letters only; Noto Emoji, loaded
// as a fallback face, has the emoji.
template <typename Engine>
class Fonts {
public:
  Fonts() {
    TestsShell::ShutdownShell();
    REQUIRE(Shell::Initialize());
    SetSystemInterface(TestsShell::GetTestsSystemInterface());
    SetRenderInterface(TestsShell::GetTestsRenderInterface());
    SetFontEngineInterface(&engine);
    REQUIRE(Initialise());
    REQUIRE(LoadFontFace("assets/LatoLatin-Regular.ttf", true));
    REQUIRE(LoadFontFace("assets/NotoEmoji-Regular.ttf", true));
  }
  ~Fonts() {
    Shutdown();
    Shell::Shutdown();
  }

  int Width(const String& text) {
    const FontFaceHandle handle =
        engine.GetFontFaceHandle("latolatin", Style::FontStyle::Normal, Style::FontWeight::Normal, 32);
    REQUIRE(handle);
    const String language = "en";
    return engine.GetStringWidth(handle, text, TextShapingContext{language}, Character::Null);
  }

private:
  Engine engine;
};

const String kHeart = "\xE2\x9D\xA4";      // U+2764, in Noto Emoji only
const String kVs16 = "\xEF\xB8\x8F";       // U+FE0F, emoji presentation
const String kVs17 = "\xF3\xA0\x84\x80";   // U+E0100
const String kZwj = "\xE2\x80\x8D";        // U+200D
const String kWoman = "\xF0\x9F\x91\xA9";  // U+1F469
const String kLaptop = "\xF0\x9F\x92\xBB"; // U+1F4BB

template <typename Engine>
void CheckIgnorablesTakeNoRoom() {
  Fonts<Engine> fonts;
  REQUIRE(fonts.Width(kHeart) > 0);
  CHECK(fonts.Width("a" + kVs16) == fonts.Width("a"));
  CHECK(fonts.Width(kHeart + kVs16) == fonts.Width(kHeart));
  CHECK(fonts.Width("a" + kVs17 + "b") == fonts.Width("ab"));
  CHECK(fonts.Width(kWoman + kZwj + kLaptop) <= fonts.Width(kWoman + kLaptop));
}

} // namespace

TEST_CASE("font.default.ignorable_code_points_without_a_glyph_take_no_room") {
  CheckIgnorablesTakeNoRoom<FontEngineInterfaceDefault>();
}

TEST_CASE("font.harfbuzz.ignorable_code_points_without_a_glyph_take_no_room") {
  CheckIgnorablesTakeNoRoom<FontEngineInterfaceHarfBuzz>();
}
