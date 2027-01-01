#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <ui/widgets/ElementFormControlTextArea.h>
#include <doctest.h>

using namespace ui;

// A page that scrolls, holding a tall text field with more lines than it shows and a short one that does not
// scroll, between spacers.
static const String text_field_touch_rml = R"(
<rml>
<head>
	<title>Test</title>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>
		div { display: block; }
		#page { width: 300px; height: 450px; overflow-y: auto; }
		.spacer { height: 100px; }
		textarea { display: block; width: 280px; height: 80px; font-size: 16px; line-height: 20px; }
		#short { height: 60px; }
	</style>
</head>
<body>
<div id="page">
	<div class="spacer"/>
	<textarea id="long"></textarea>
	<div class="spacer"/>
	<textarea id="short"></textarea>
	<div class="spacer"/><div class="spacer"/><div class="spacer"/><div class="spacer"/>
</div>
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
  }
  void Hold(double seconds) {
    time += seconds;
    system->SetManualTime(time);
    context->Update();
  }
  void UpAt(Vector2f offset) {
    system->SetManualTime(time);
    context->ProcessTouchEnd(TouchList{Touch{TouchId(1), start + offset}}, 0);
    time += 1.0; // the next touch is not a double tap
  }
  // Swipes up by `distance` in 10px steps, then lets any coast stop.
  void SwipeUp(Vector2f at, float distance) {
    Down(at);
    for (float y = 10.f; y <= distance; y += 10.f)
      MoveBy({0.f, -y});
    UpAt({0.f, -distance});
    for (int frame = 0; frame < 200; ++frame) {
      time += 0.016;
      system->SetManualTime(time);
      context->Update();
    }
  }
};

struct Page {
  Context* context = nullptr;
  ElementDocument* document = nullptr;
  ElementFormControlTextArea* long_field = nullptr;
  ElementFormControlTextArea* short_field = nullptr;
  Element* page = nullptr;
  Finger finger;

  Page() {
    context = TestsShell::GetContext();
    REQUIRE(context);
    finger = {context, TestsShell::GetTestsSystemInterface()};
    finger.system->SetManualTime(finger.time);
    document = context->LoadDocumentFromMemory(text_field_touch_rml);
    REQUIRE(document);
    document->Show();
    long_field = ui_dynamic_cast<ElementFormControlTextArea*>(document->GetElementById("long"));
    short_field = ui_dynamic_cast<ElementFormControlTextArea*>(document->GetElementById("short"));
    page = document->GetElementById("page");
    REQUIRE(long_field);
    REQUIRE(short_field);
    String lines;
    for (int line = 1; line <= 20; ++line)
      lines += "line " + ToString(line) + "\n";
    long_field->SetValue(lines);
    short_field->SetValue("one line");
    context->Update();
    context->Render();
  }
  ~Page() {
    document->Close();
    TestsShell::ShutdownShell();
  }

  // A point inside `field`'s content, `dy` below its top.
  static Vector2f In(Element* field, float dy) {
    return field->GetAbsoluteOffset(BoxArea::Content) + Vector2f(1.f, dy);
  }
  static int Caret(ElementFormControlTextArea* field) {
    int start = -1, end = -1;
    field->GetSelection(&start, &end, nullptr);
    return start;
  }
};

} // namespace

TEST_CASE("text_field_touch.a swipe on a field with more lines than it shows scrolls it, not the caret") {
  Page p;
  p.long_field->Focus();
  p.long_field->SetSelectionRange(0, 0);
  p.context->Update();
  REQUIRE(p.long_field->GetScrollTop() == 0.f);

  p.finger.SwipeUp(Page::In(p.long_field, 50.f), 60.f);

  CHECK(p.long_field->GetScrollTop() > 30.f);
  CHECK(Page::Caret(p.long_field) == 0);
  CHECK(p.context->GetFocusElement() == p.long_field);
}

TEST_CASE("text_field_touch.a swipe that starts on a field that is not focused does not focus it") {
  Page p;
  p.finger.SwipeUp(Page::In(p.long_field, 50.f), 60.f);
  CHECK(p.long_field->GetScrollTop() > 30.f);
  CHECK(p.context->GetFocusElement() != p.long_field);
}

TEST_CASE("text_field_touch.a swipe on a field that cannot scroll scrolls the page around it") {
  Page p;
  p.short_field->Focus();
  p.context->Update();
  REQUIRE(p.page->GetScrollTop() == 0.f);

  p.finger.SwipeUp(Page::In(p.short_field, 10.f), 80.f);

  CHECK(p.page->GetScrollTop() > 40.f);
  CHECK(p.short_field->GetScrollTop() == 0.f);
}

TEST_CASE("text_field_touch.a tap focuses the field and puts the caret where the finger lifts") {
  Page p;
  // The third line: "line 1\nline 2\n" is 14 characters before it.
  const Vector2f third_line = Page::In(p.long_field, 50.f);
  p.finger.Down(third_line);
  CHECK(p.context->GetFocusElement() != p.long_field); // not on the press: it may still become a swipe
  p.finger.UpAt({});
  p.context->Update();

  CHECK(p.context->GetFocusElement() == p.long_field);
  CHECK(Page::Caret(p.long_field) == 14);
  CHECK(p.long_field->GetScrollTop() == 0.f);
}

TEST_CASE(
    "text_field_touch.a hold focuses the field, then the caret follows the finger and the menu opens on release") {
  Page p;
  int menus = 0;
  p.context->SetTouchLongPressCallback([&menus](Vector2i, Element*) { ++menus; });

  p.finger.Down(Page::In(p.long_field, 10.f));
  p.finger.Hold(0.6);
  CHECK(p.context->GetFocusElement() == p.long_field);
  CHECK(p.context->GetTextLoupeState().active);

  // Down to the third line: the caret moves with the finger, and the field does not scroll.
  for (float y = 10.f; y <= 40.f; y += 10.f)
    p.finger.MoveBy({0.f, y});
  CHECK(Page::Caret(p.long_field) == 14);
  CHECK(p.long_field->GetScrollTop() == 0.f);

  p.finger.UpAt({0.f, 40.f});
  CHECK(menus == 1);
  CHECK_FALSE(p.context->GetTextLoupeState().active);
  p.context->SetTouchLongPressCallback({});
}
