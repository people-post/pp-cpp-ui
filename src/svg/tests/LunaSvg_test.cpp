// The vendored LunaSVG and PlutoVG with pp's changes (THIRD_PARTY_NOTICES.md): each case was undefined behaviour or a
// wrong box, found by fuzzing the renderer, and the sanitizer job runs them; the last is the build's font setting.
#include <doctest.h>
#include <lunasvg.h>

#include <cstdint>
#include <memory>
#include <string>

namespace {

std::unique_ptr<lunasvg::Document> Load(const std::string& svg) {
  auto document = lunasvg::Document::loadFromData(svg);
  REQUIRE(document);
  return document;
}

/** The alpha of pixel (x, y): the bitmap is ARGB32 premultiplied, so alpha is the byte at 3 (little endian). */
int AlphaAt(const lunasvg::Bitmap& bitmap, const int x, const int y) {
  REQUIRE(!bitmap.isNull());
  REQUIRE(x < bitmap.width());
  REQUIRE(y < bitmap.height());
  const uint32_t pixel = *reinterpret_cast<const uint32_t*>(bitmap.data() + y * bitmap.stride() + x * 4);
  return static_cast<int>(pixel >> 24);
}

bool AnyDrawn(const lunasvg::Bitmap& bitmap) {
  for (int y = 0; y < bitmap.height(); ++y) {
    for (int x = 0; x < bitmap.width(); ++x) {
      if (AlphaAt(bitmap, x, y) != 0) {
        return true;
      }
    }
  }
  return false;
}

} // namespace

TEST_CASE("lunasvg.a_line_drawn_leftward_or_upward_has_a_box_of_positive_size") {
  // Its box was (7, 9, -6, -7), which failed an assertion when the line was drawn in a group (its opacity).
  const auto document = Load(R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20">
    <line id="l" x1="7" y1="9" x2="1" y2="2" opacity="0.5"/><use x="4" y="2"/></svg>)");
  const lunasvg::Box box = document->getElementById("l").getBoundingBox();
  CHECK(box.x == 1.f);
  CHECK(box.y == 2.f);
  CHECK(box.w == 6.f);
  CHECK(box.h == 7.f);
  CHECK_FALSE(document->renderToBitmap().isNull());
}

TEST_CASE("lunasvg.an_empty_stroke_and_an_empty_fill_in_a_clip_draw_nothing") {
  // A stroked path of one point copied from a null border (memcpy(dst, NULL, 0)); a shape that fills nothing inside
  // an inner svg's clip offset a null span list (NULL + 0).
  const auto document = Load(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">
    <path d="M5 5" stroke="black" stroke-width="2"/>
    <svg x="1" y="1" width="5" height="5" viewBox="0 0 5 5"><path d="M1 1"/><rect width="0" height="3"/></svg>
    <rect x="8" y="8" width="2" height="2"/></svg>)");
  const lunasvg::Bitmap bitmap = document->renderToBitmap();
  CHECK(AlphaAt(bitmap, 5, 5) == 0);
  CHECK(AlphaAt(bitmap, 9, 9) == 255);
}

TEST_CASE("lunasvg.huge_coordinates_are_held_before_they_become_integers") {
  // A float out of the integer's range made the cast undefined; the part on the surface draws as before.
  const auto document = Load(R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20">
    <path d="M0 0 L1e30 0 L0 10 Z"/></svg>)");
  const lunasvg::Bitmap bitmap = document->renderToBitmap();
  CHECK(AlphaAt(bitmap, 2, 5) == 255);
  CHECK(AlphaAt(bitmap, 2, 15) == 0);

  // A marker 822222 wide, drawn scaled up, is clipped by a rectangle whose coordinates' products (in the
  // rasterizer's finer units) overflowed 64 bits.
  const auto marker = Load(R"(<svg xmlns="http://www.w3.org/2000/svg"><marker id="" viewBox="0 0 1 9"
    markerWidth="822222" orient="auto"></marker><path d="M2 4"/></svg>)");
  CHECK_FALSE(marker->renderToBitmap(128, 128).isNull());
}

TEST_CASE("lunasvg.text_draws_only_in_the_faces_the_program_adds") {
  // Built with LUNASVG_DISABLE_LOAD_SYSTEM_FONTS (cmake/PpUiVendors.cmake): no face of the machine's is found, so a
  // text in a family nobody added draws nothing, the same on every machine.
  const auto document = Load(R"(<svg xmlns="http://www.w3.org/2000/svg" width="60" height="20">
    <text x="0" y="15" font-family="sans-serif" font-size="14">Text</text></svg>)");
  CHECK_FALSE(AnyDrawn(document->renderToBitmap()));
}
