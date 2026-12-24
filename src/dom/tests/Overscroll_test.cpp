#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <ui/dom/ElementUtilities.h>
#include <doctest.h>

using namespace ui;

// A list whose two rows fit in it, which a finger can still pull past its edges (`scroll` keeps the rubber band on
// with nothing to scroll; `contain` lets a touch on a list that fits pick it), with room above and below it.
static const String overscroll_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<style>
		body { margin: 0; }
		div { display: block; }
		#list { position: absolute; left: 0; top: 100px; width: 300px; height: 200px; overflow-y: scroll;
			overscroll-behavior: contain; }
		scrollbarvertical { width: 0px; }
		.row { height: 50px; }
	</style>
</head>
<body>
<div id="list"><div class="row" id="first"/><div class="row" id="last"/></div>
</body>
</rml>
)";

namespace {
// One finger on a manual clock, one move per 16ms frame.
struct Finger {
  Context* context;
  TestsSystemInterface* system;
  double time = 10.0;
  Vector2f start;

  void Down(Vector2f at) {
    start = at;
    system->SetManualTime(time);
    context->ProcessTouchStart(TouchList{Touch{TouchId(1), at}}, 0);
  }
  void MoveBy(Vector2f offset) {
    time += 0.016;
    system->SetManualTime(time);
    context->ProcessTouchMove(TouchList{Touch{TouchId(1), start + offset}}, 0);
    context->Update();
  }
  void UpAt(Vector2f offset) {
    system->SetManualTime(time);
    context->ProcessTouchEnd(TouchList{Touch{TouchId(1), start + offset}}, 0);
    for (double end = time + 3.0; time < end;) { // the spring back
      time += 0.016;
      system->SetManualTime(time);
      context->Update();
    }
  }
};

// The clipping region the list puts on one of its rows, if any.
bool ClipOf(Element* row, Rectanglei& clip) {
  return ElementUtilities::GetClippingRegion(row, clip);
}
} // namespace

// A scroller cuts its content at its box only when the content overflows it. Pulled past an edge, a scroller whose
// content fits drew that content outside its box (over whatever was beside it) and took presses there for it.
TEST_CASE("overscroll_clip") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);
  TestsSystemInterface* system_interface = TestsShell::GetTestsSystemInterface();
  system_interface->SetManualTime(10.0);

  ElementDocument* document = context->LoadDocumentFromMemory(overscroll_doc_rml);
  REQUIRE(document);
  document->Show();
  context->Update();
  context->Render();

  Element* list = document->GetElementById("list");
  Element* first = document->GetElementById("first");
  Element* last = document->GetElementById("last");
  REQUIRE(list->GetScrollHeight() <= list->GetClientHeight());
  const float top = list->GetAbsoluteTop();
  const float bottom = top + list->GetClientHeight();

  Rectanglei clip;
  CHECK_FALSE(ClipOf(first, clip)); // at rest nothing is outside, so nothing is cut (as before)

  Finger finger{context, system_interface};
  const Vector2f on_list(150.f, top + 150.f);

  SUBCASE("pulled up past its top, its rows are cut at its top and take no press above it") {
    finger.Down(on_list);
    for (int i = 1; i <= 8; ++i) {
      finger.MoveBy({0.f, -15.f * static_cast<float>(i)});
    }
    REQUIRE(list->GetScrollTop() > 20.f);
    REQUIRE(first->GetAbsoluteTop() < top - 10.f); // the first row is partly above the list
    REQUIRE(ClipOf(first, clip));
    CHECK(static_cast<float>(clip.Top()) >= top - 0.5f);
    CHECK(static_cast<float>(clip.Bottom()) <= bottom + 0.5f);
    CHECK(context->GetElementAtPoint({150.f, top - 5.f}) != first);
    CHECK(context->GetElementAtPoint({150.f, top + 5.f}) == first);
    finger.UpAt({0.f, -120.f});
  }

  SUBCASE("pulled down past its top, its rows stay cut at its box") {
    finger.Down(on_list);
    for (int i = 1; i <= 8; ++i) {
      finger.MoveBy({0.f, 15.f * static_cast<float>(i)});
    }
    REQUIRE(list->GetScrollTop() < -20.f);
    REQUIRE(ClipOf(last, clip));
    CHECK(static_cast<float>(clip.Top()) >= top - 0.5f);
    CHECK(static_cast<float>(clip.Bottom()) <= bottom + 0.5f);
    finger.UpAt({0.f, 120.f});
  }

  document->Close();
  context->Update();
}

// Let go past an edge, a scroller springs back all the way. Its offset is whole pixels, and the spring read it back
// each frame, so near the edge a frame's step rounded to nothing: a list that fits stopped 4px short and stayed there.
TEST_CASE("overscroll_settle") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);
  TestsSystemInterface* system_interface = TestsShell::GetTestsSystemInterface();
  system_interface->SetManualTime(10.0);

  ElementDocument* document = context->LoadDocumentFromMemory(overscroll_doc_rml);
  REQUIRE(document);
  document->Show();
  context->Update();

  Element* list = document->GetElementById("list");
  Finger finger{context, system_interface};
  const Vector2f on_list(150.f, list->GetAbsoluteTop() + 150.f);

  for (const float pull : {-120.f, 120.f, -40.f, 40.f}) {
    CAPTURE(pull);
    finger.Down(on_list);
    for (int i = 1; i <= 8; ++i) {
      finger.MoveBy({0.f, pull * static_cast<float>(i) / 8.f});
    }
    REQUIRE(list->GetScrollTop() != 0.f);
    finger.UpAt({0.f, pull});
    CHECK(list->GetScrollTop() == 0.f);
  }

  document->Close();
  context->Update();
}
