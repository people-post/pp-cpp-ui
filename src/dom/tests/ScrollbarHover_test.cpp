#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <doctest.h>

using namespace ui;

// A scrolling list with a 12px scrollbar, and an overlay that really sits on top of the list's bar region.
static const String scrollbar_hover_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<style>
		body { margin: 0; }
		div { display: block; }
		#list { position: absolute; left: 0; top: 0; width: 300px; height: 200px; overflow-y: scroll; }
		.row { height: 50px; }
		#overlay { position: absolute; z-index: 10; left: 280px; top: 150px; width: 20px; height: 40px; }
		scrollbarvertical { width: 12px; }
		slidertrack { background: #888; }
		sliderbar { width: 12px; min-height: 20px; background: #fff; }
		slidertrack:active, sliderbar:active { background: #f00; }
	</style>
</head>
<body>
<div id="list">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div id="overlay"/>
</div>
</body>
</rml>
)";

namespace {
// The sliderbar / track of an element's vertical scrollbar.
Element* FindByTag(Element* parent, const char* tag) {
  for (int i = 0; i < parent->GetNumChildren(true); ++i) {
    Element* child = parent->GetChild(i);
    if (child->GetTagName() == tag)
      return child;
    if (Element* found = FindByTag(child, tag))
      return found;
  }
  return nullptr;
}

Vector2f Middle(Element* element) {
  return element->GetAbsoluteOffset(BoxArea::Border) + element->GetBox().GetSize(BoxArea::Border) * 0.5f;
}

void MoveTo(Context* context, Vector2f at) {
  context->ProcessMouseMove(int(at.x), int(at.y), 0);
  context->Update();
}
} // namespace

TEST_CASE("scrollbar_hover") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);

  ElementDocument* document = context->LoadDocumentFromMemory(scrollbar_hover_doc_rml);
  REQUIRE(document);
  document->Show();
  context->Update();
  context->Render();

  Element* list = document->GetElementById("list");
  Element* bar = FindByTag(list, "sliderbar");
  Element* track = FindByTag(list, "slidertrack");
  REQUIRE(bar);
  REQUIRE(track);
  REQUIRE(list->GetScrollHeight() > list->GetClientHeight());

  SUBCASE("the pointer over the sliderbar hovers the sliderbar, not the list") {
    MoveTo(context, Middle(bar));
    CHECK(context->GetHoverElement() == bar);
  }

  SUBCASE("the pointer over the track hovers the track") {
    const Vector2f below_bar(
        Middle(track).x, bar->GetAbsoluteOffset(BoxArea::Border).y + bar->GetBox().GetSize(BoxArea::Border).y + 30.f);
    MoveTo(context, below_bar);
    CHECK(context->GetHoverElement() == track);
  }

  SUBCASE("the pointer beside the bar, on a row, hovers the row") {
    MoveTo(context, Middle(bar) - Vector2f(100.f, 0.f));
    CHECK(context->GetHoverElement()->GetParentNode() == list);
    CHECK(context->GetHoverElement()->IsClassSet("row"));
  }

  SUBCASE("pressing the sliderbar and moving down drags it and scrolls the list") {
    REQUIRE(list->GetScrollTop() == 0.f);
    const Vector2f start = Middle(bar);
    MoveTo(context, start);
    context->ProcessMouseButtonDown(0, 0);
    MoveTo(context, start + Vector2f(0.f, 30.f));
    MoveTo(context, start + Vector2f(0.f, 60.f));
    CHECK(list->GetScrollTop() > 0.f);
    const float after_drag = list->GetScrollTop();
    context->ProcessMouseButtonUp(0, 0);
    context->Update();
    CHECK(list->GetScrollTop() == doctest::Approx(after_drag));
    // The thumb moved down with the list.
    CHECK(Middle(bar).y > start.y);
  }

  SUBCASE("clicking the track below the sliderbar pages the list down") {
    const float bar_bottom = bar->GetAbsoluteOffset(BoxArea::Border).y + bar->GetBox().GetSize(BoxArea::Border).y;
    const Vector2f below_bar(Middle(track).x, bar_bottom + 20.f);
    MoveTo(context, below_bar);
    context->ProcessMouseButtonDown(0, 0);
    context->ProcessMouseButtonUp(0, 0);
    context->Update();
    // The page scroll animates; let it finish.
    TestsSystemInterface* system = TestsShell::GetTestsSystemInterface();
    for (double t = 20.0; t < 22.0; t += 0.016) {
      system->SetManualTime(t);
      context->Update();
    }
    CHECK(list->GetScrollTop() > 0.f);
  }

  SUBCASE("content that really sits on top of the bar still takes the hover") {
    Element* overlay = document->GetElementById("overlay");
    // Its right part covers the scrollbar's strip (x 288..300).
    MoveTo(context, Vector2f(294.f, 170.f));
    CHECK(context->GetHoverElement() == overlay);
  }

  document->Close();
}
