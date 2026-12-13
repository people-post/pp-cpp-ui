#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <ui/dom/Event.h>
#include <ui/dom/EventListener.h>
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
  TestsShell::ShutdownShell();
}

// ---- Risk probes: what an unstyled / zeroed scrollbar does to taps and touches --------------------------------------

// Four scrollers side by side-ish (stacked in y), each 300x200 at x=0: default bars, width:0 bars, pointer-events:none
// bars, and a default bar over rows that carry a button reaching the content box's right edge.
static const String scrollbar_risk_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<style>
		body { margin: 0; }
		div { display: block; }
		.scroller { position: absolute; left: 0; width: 300px; height: 200px; overflow-y: scroll; }
		#def { top: 0; }
		#zero { top: 210px; }
		#none { top: 420px; }
		#btn { top: 630px; }
		#abs { top: 840px; }
		#opt { top: 0; left: 320px; }
		#dn { top: 210px; left: 320px; }
		.off scrollbarvertical { pointer-events: none; }
		.off.on scrollbarvertical { pointer-events: auto; }
		#dn scrollbarvertical { display: none; }
		#card { top: 420px; left: 320px; }
		#hz { top: 630px; left: 320px; overflow-y: hidden; overflow-x: scroll; }
		#hz scrollbarhorizontal { height: 0px; }
		#hz .wide { width: 900px; height: 184px; margin: 0px 0px 16px 0px; }
		#card scrollbarvertical { width: 0px; }
		.card { height: 40px; margin: 0px 16px 10px 16px; }
		.row { height: 50px; }
		#zero scrollbarvertical { width: 0px; }
		#none scrollbarvertical { pointer-events: none; }
		.fill { width: 100%; height: 50px; }
		#abs .edge { position: absolute; right: 0px; top: 0px; width: 20px; height: 50px; }
	</style>
</head>
<body>
<div id="def" class="scroller">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="zero" class="scroller">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="none" class="scroller">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="btn" class="scroller">
	<div class="fill" id="btnrow"><button id="b1" style="display: block; width: 100%; height: 50px;"/></div>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="abs" class="scroller">
	<div class="row" style="position: relative;"><button class="edge" id="b2"/></div>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="opt" class="scroller off on">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="dn" class="scroller">
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
	<div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/><div class="row"/>
</div>
<div id="card" class="scroller">
	<div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/><div class="card"/>
</div>
<div id="hz" class="scroller">
	<div class="wide"/>
</div>
</body>
</rml>
)";

namespace {
struct ClickCounter : public EventListener {
  int count = 0;
  void ProcessEvent(Event&) override { ++count; }
};

void Tap(Context* context, Vector2f at) {
  MoveTo(context, at);
  context->ProcessMouseButtonDown(0, 0);
  context->ProcessMouseButtonUp(0, 0);
  context->Update();
}

void Settle(Context* context) {
  TestsSystemInterface* system = TestsShell::GetTestsSystemInterface();
  for (double t = 20.0; t < 22.0; t += 0.016) {
    system->SetManualTime(t);
    context->Update();
  }
}

Vector2f GutterPoint(Element* scroller, float y) {
  const Vector2f origin = scroller->GetAbsoluteOffset(BoxArea::Border);
  return {origin.x + scroller->GetBox().GetSize(BoxArea::Border).x - 5.f, origin.y + y};
}

// One finger driven through the touch API on a manual clock.
struct Finger {
  Context* context;
  double time = 30.0;
  Vector2f start;
  void Down(Vector2f at) {
    start = at;
    TestsShell::GetTestsSystemInterface()->SetManualTime(time);
    context->ProcessTouchStart(TouchList{Touch{TouchId(1), at}}, 0);
  }
  void MoveBy(Vector2f offset) {
    time += 0.016;
    TestsShell::GetTestsSystemInterface()->SetManualTime(time);
    context->ProcessTouchMove(TouchList{Touch{TouchId(1), start + offset}}, 0);
  }
  void UpAt(Vector2f offset) {
    TestsShell::GetTestsSystemInterface()->SetManualTime(time);
    context->ProcessTouchEnd(TouchList{Touch{TouchId(1), start + offset}}, 0);
    context->Update();
  }
};
} // namespace

TEST_CASE("scrollbar_risk") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);
  TestsShell::GetTestsSystemInterface()->SetManualTime(10.0);

  ElementDocument* document = context->LoadDocumentFromMemory(scrollbar_risk_doc_rml);
  REQUIRE(document);
  document->Show();
  context->Update();
  context->Render();

  Element* def = document->GetElementById("def");
  Element* zero = document->GetElementById("zero");
  Element* none = document->GetElementById("none");

  SUBCASE("default bar: the empty gutter hovers a scrollbar part and a tap on the track pages the list") {
    Element* bar = FindByTag(def, "sliderbar");
    const float below = bar->GetAbsoluteOffset(BoxArea::Border).y - def->GetAbsoluteOffset(BoxArea::Border).y +
                        bar->GetBox().GetSize(BoxArea::Border).y + 20.f;
    MoveTo(context, GutterPoint(def, below));
    Element* hover = context->GetHoverElement();
    REQUIRE(hover);
    CHECK(hover->GetTagName() == "slidertrack");
    Tap(context, GutterPoint(def, below));
    Settle(context);
    CHECK(def->GetScrollTop() > 0.f);
  }

  SUBCASE("default bar: layout reserves the gutter, so a row's right edge stays left of the bar") {
    Element* root = FindByTag(def, "scrollbarvertical");
    Element* row = def->GetChild(0);
    const float row_right = row->GetAbsoluteOffset(BoxArea::Border).x + row->GetBox().GetSize(BoxArea::Border).x;
    CHECK(row_right <= root->GetAbsoluteOffset(BoxArea::Border).x + 0.5f);
  }

  SUBCASE("width:0 bar: no gutter is reserved and the bar takes no pointer input") {
    CHECK(zero->GetClientWidth() == doctest::Approx(300.f));
    const Vector2f at = GutterPoint(zero, 100.f);
    MoveTo(context, at);
    Element* hover = context->GetHoverElement();
    REQUIRE(hover);
    // A bar the author sized to zero is inert: it must not intercept taps meant for the content beneath.
    CHECK(hover->GetTagName() != "slidertrack");
    CHECK(hover->GetTagName() != "sliderbar");
    const float scroll_before = zero->GetScrollTop();
    Tap(context, GutterPoint(zero, 180.f));
    Settle(context);
    CHECK(zero->GetScrollTop() == doctest::Approx(scroll_before));
  }

  SUBCASE("pointer-events:none on the bar: the gutter hovers the row and a tap does not page") {
    const Vector2f at = GutterPoint(none, 150.f);
    MoveTo(context, at);
    Element* hover = context->GetHoverElement();
    REQUIRE(hover);
    CHECK(hover->GetTagName() != "slidertrack");
    CHECK(hover->GetTagName() != "sliderbar");
    Tap(context, at);
    Settle(context);
    CHECK(none->GetScrollTop() == doctest::Approx(0.f));
  }

  SUBCASE("button in a row that fills the content box still gets its click next to a default bar") {
    Element* b1 = document->GetElementById("b1");
    ClickCounter clicks;
    b1->AddEventListener(EventId::Click, &clicks);
    const Vector2f right_edge_of_button =
        b1->GetAbsoluteOffset(BoxArea::Border) + b1->GetBox().GetSize(BoxArea::Border) - Vector2f(3.f, 25.f);
    Tap(context, right_edge_of_button);
    CHECK(clicks.count == 1);
    // The counter lives in this subcase: detach it before it goes.
    b1->RemoveEventListener(EventId::Click, &clicks);
  }

  SUBCASE("an absolutely positioned button over the bar region wins the hover and gets its click") {
    Element* b2 = document->GetElementById("b2");
    ClickCounter clicks;
    b2->AddEventListener(EventId::Click, &clicks);
    // right:0 of the row is the content box's right edge.
    const Vector2f p =
        b2->GetAbsoluteOffset(BoxArea::Border) + b2->GetBox().GetSize(BoxArea::Border) - Vector2f(3.f, 25.f);
    Tap(context, p);
    CHECK(clicks.count == 1);
    // The counter lives in this subcase: detach it before it goes.
    b2->RemoveEventListener(EventId::Click, &clicks);
  }

  SUBCASE("touch: a tap on the default track pages the list (same click path as the mouse)") {
    Element* bar = FindByTag(def, "sliderbar");
    const float below = bar->GetAbsoluteOffset(BoxArea::Border).y - def->GetAbsoluteOffset(BoxArea::Border).y +
                        bar->GetBox().GetSize(BoxArea::Border).y + 20.f;
    Finger finger{context};
    finger.Down(GutterPoint(def, below));
    finger.UpAt({0.f, 0.f});
    Settle(context);
    CHECK(def->GetScrollTop() > 0.f);
  }

  SUBCASE("touch: a drag that starts on the default track scrolls the content like a finger") {
    Element* bar = FindByTag(def, "sliderbar");
    const float below = bar->GetAbsoluteOffset(BoxArea::Border).y - def->GetAbsoluteOffset(BoxArea::Border).y +
                        bar->GetBox().GetSize(BoxArea::Border).y + 20.f;
    Finger finger{context};
    finger.Down(GutterPoint(def, below));
    for (int i = 1; i <= 6; ++i)
      finger.MoveBy({0.f, -10.f * float(i)});
    const float during = def->GetScrollTop();
    finger.UpAt({0.f, -60.f});
    CHECK(during > 0.f);
  }

  SUBCASE("touch: a drag that starts on the thumb of a default bar drags the thumb") {
    Element* bar = FindByTag(def, "sliderbar");
    Finger finger{context};
    finger.Down(Middle(bar));
    for (int i = 1; i <= 6; ++i)
      finger.MoveBy({0.f, 10.f * float(i)});
    const float during = def->GetScrollTop();
    finger.UpAt({0.f, 60.f});
    CHECK(during > 0.f);
  }

  SUBCASE(
      "pointer-events:none default with a later pointer-events:auto opt-in: the opted-in bar is interactive again") {
    Element* opt = document->GetElementById("opt");
    Element* bar = FindByTag(opt, "sliderbar");
    const float below = bar->GetAbsoluteOffset(BoxArea::Border).y - opt->GetAbsoluteOffset(BoxArea::Border).y +
                        bar->GetBox().GetSize(BoxArea::Border).y + 20.f;
    MoveTo(context, GutterPoint(opt, below));
    CHECK(context->GetHoverElement()->GetTagName() == "slidertrack");
  }

  SUBCASE("display:none bar: no gutter, no hover on a bar part, tap does not page") {
    Element* dn = document->GetElementById("dn");
    const Vector2f at = GutterPoint(dn, 150.f);
    MoveTo(context, at);
    CHECK(context->GetHoverElement()->GetTagName() != "slidertrack");
    CHECK(context->GetHoverElement()->GetTagName() != "sliderbar");
    Tap(context, at);
    Settle(context);
    CHECK(dn->GetScrollTop() == doctest::Approx(0.f));
  }

  SUBCASE(
      "width:0 bar + cards with 16px side margins: the margin strip is not the bar, taps and drags go to the content") {
    Element* card = document->GetElementById("card");
    const Vector2f at = GutterPoint(card, 20.f);
    MoveTo(context, at);
    Element* hover = context->GetHoverElement();
    REQUIRE(hover);
    CHECK(hover->GetTagName() != "slidertrack");
    CHECK(hover->GetTagName() != "sliderbar");
    Tap(context, GutterPoint(card, 150.f));
    Settle(context);
    CHECK(card->GetScrollTop() == doctest::Approx(0.f));
    // A touch drag that starts in the strip scrolls the content like a finger (finger up -> content down).
    Finger finger{context};
    finger.time = 50.0;
    finger.Down(GutterPoint(card, 20.f));
    for (int i = 1; i <= 6; ++i)
      finger.MoveBy({0.f, -10.f * float(i)});
    finger.UpAt({0.f, -60.f});
    CHECK(card->GetScrollTop() > 0.f);
    CHECK(card->GetScrollTop() < 100.f);
  }

  SUBCASE("width:0 bar + cards: a mouse drag from the margin strip does not move an invisible thumb") {
    Element* card = document->GetElementById("card");
    const Vector2f at = GutterPoint(card, 20.f);
    MoveTo(context, at);
    context->ProcessMouseButtonDown(0, 0);
    MoveTo(context, at + Vector2f(0.f, 120.f));
    context->ProcessMouseButtonUp(0, 0);
    Settle(context);
    CHECK(card->GetScrollTop() == doctest::Approx(0.f));
  }

  SUBCASE("height:0 horizontal bar: no input is taken from the strip along the bottom edge") {
    Element* hz = document->GetElementById("hz");
    REQUIRE(FindByTag(hz, "scrollbarhorizontal"));
    CHECK(hz->GetClientHeight() == doctest::Approx(200.f));
    const Vector2f origin = hz->GetAbsoluteOffset(BoxArea::Border);
    const Vector2f at = {origin.x + 150.f, origin.y + hz->GetBox().GetSize(BoxArea::Border).y - 5.f};
    MoveTo(context, at);
    Element* hover = context->GetHoverElement();
    REQUIRE(hover);
    CHECK(hover->GetTagName() != "slidertrack");
    CHECK(hover->GetTagName() != "sliderbar");
    Tap(context, {origin.x + 280.f, at.y});
    Settle(context);
    CHECK(hz->GetScrollLeft() == doctest::Approx(0.f));
    Finger finger{context};
    finger.time = 60.0;
    finger.Down(at);
    for (int i = 1; i <= 6; ++i)
      finger.MoveBy({-10.f * float(i), 0.f});
    finger.UpAt({-60.f, 0.f});
    CHECK(hz->GetScrollLeft() > 0.f);
  }

  SUBCASE("wheel over the default gutter scrolls the list") {
    MoveTo(context, GutterPoint(def, 100.f));
    context->ProcessMouseWheel(Vector2f(0.f, 1.f), 0);
    Settle(context);
    CHECK(def->GetScrollTop() > 0.f);
  }

  document->Close();
  TestsShell::ShutdownShell();
}
