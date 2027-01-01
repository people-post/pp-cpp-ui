#include "TestsShell.h"
#include "TestsInterface.h"
#include <ui/core/Core.h>
#include <ui/data/DataModelHandle.h>
#include <ui/base/TextInputContext.h>
#include <ui/base/TextInputHandler.h>
#include <ui/base/TextInputMethodEditor.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <ui/dom/EventListener.h>
#include <ui/widgets/ElementFormControl.h>
#include <ui/widgets/ElementFormControlInput.h>
#include <ui/widgets/ElementFormControlTextArea.h>
#include <doctest.h>
#include <random>

using namespace ui;

static const String text_input_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>
		input, textarea { display: block; width: 300px; }
		textarea { height: 100px; }
	</style>
</head>
<body>
<input type="text" id="input"/>
<textarea id="area"></textarea>
</body>
</rml>
)";

namespace {

// Test system interface with an in-memory clipboard.
class ClipboardSystemInterface : public TestsSystemInterface {
public:
  void SetClipboardText(const String& text) override { clipboard = text; }
  void GetClipboardText(String& text) override { text = clipboard; }
  String clipboard;
};

// Captures the text input context of the focused widget, like a platform IME handler would.
class CapturingTextInputHandler : public TextInputHandler {
public:
  void OnActivate(TextInputContext* c) override { context = c; }
  void OnDeactivate(TextInputContext*) override {}
  void OnDestroy(TextInputContext* c) override {
    if (context == c)
      context = nullptr;
  }
  TextInputContext* context = nullptr;
};

struct Fixture {
  Context* context = nullptr;
  ElementDocument* document = nullptr;
  ElementFormControl* control = nullptr;

  explicit Fixture(const char* id, Context* in_context = nullptr, const String& rml = text_input_doc_rml) {
    context = in_context ? in_context : TestsShell::GetContext();
    REQUIRE(context);
    document = context->LoadDocumentFromMemory(rml);
    REQUIRE(document);
    document->Show();
    context->Update();
    context->Render();
    control = ui_dynamic_cast<ElementFormControl*>(document->GetElementById(id));
    REQUIRE(control);
    control->Focus();
    context->Update();
  }
  ~Fixture() {
    document->Close();
    TestsShell::ShutdownShell();
  }

  void Type(const String& s) { context->ProcessTextInput(s); }
  void Key(Input::KeyIdentifier key, int mods = 0) {
    context->ProcessKeyDown(key, mods);
    context->ProcessKeyUp(key, mods);
  }
  String Value() const { return control->GetValue(); }
};

} // namespace

TEST_SUITE_BEGIN("WidgetTextInput");

TEST_CASE("backspace removes CJK characters one at a time") {
  for (const char* id : {"input", "area"}) {
    Fixture f(id);
    f.Type("\xe4\xbd\xa0\xe5\xa5\xbd"); // 你好
    CHECK(f.Value() == "\xe4\xbd\xa0\xe5\xa5\xbd");
    f.Key(Input::KI_BACK);
    CHECK(f.Value() == "\xe4\xbd\xa0");
    f.Key(Input::KI_BACK);
    CHECK(f.Value() == "");
  }
}

TEST_CASE("backspace on mixed ASCII and CJK") {
  Fixture f("input");
  f.Type(
      "a\xe4\xbd\xa0"
      "b");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "a\xe4\xbd\xa0");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "a");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "");
}

TEST_CASE("delete forward removes a CJK character") {
  Fixture f("input");
  f.Type("\xe4\xbd\xa0\xe5\xa5\xbd");
  f.Key(Input::KI_HOME);
  f.Key(Input::KI_DELETE);
  CHECK(f.Value() == "\xe5\xa5\xbd");
}

TEST_CASE("arrow keys move over whole CJK characters") {
  Fixture f("input");
  f.Type("\xe4\xbd\xa0\xe5\xa5\xbd");
  f.Key(Input::KI_LEFT);
  f.Type("X");
  CHECK(f.Value() ==
        "\xe4\xbd\xa0"
        "X\xe5\xa5\xbd");
  f.Key(Input::KI_HOME);
  f.Key(Input::KI_RIGHT);
  f.Type("Y");
  CHECK(f.Value() ==
        "\xe4\xbd\xa0"
        "YX\xe5\xa5\xbd");
}

TEST_CASE("backspace removes an emoji with skin tone and a flag in one press") {
  Fixture f("input");
  f.Type("\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd"); // thumbs up + medium skin tone
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "");
  f.Type("\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3"); // CN flag
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "");
}

TEST_CASE("backspace removes three flags one flag at a time") {
  const String cn = "\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3";
  const String jp = "\xf0\x9f\x87\xaf\xf0\x9f\x87\xb5";
  Fixture f("input");
  f.Type(cn + jp + cn);
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == cn + jp);
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == cn);
}

TEST_CASE("arrow keys move over a whole Indic conjunct and a letter with its marks") {
  const String ksi = "\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7\xe0\xa4\xbf"; // KA VIRAMA SSA I-sign
  const String e_acute = "e\xcc\x81";
  Fixture f("input");
  f.Type(ksi + e_acute);
  f.Key(Input::KI_LEFT);
  f.Type("X");
  CHECK(f.Value() == ksi + "X" + e_acute);
  f.Key(Input::KI_HOME);
  f.Key(Input::KI_RIGHT);
  f.Type("Y");
  CHECK(f.Value() == ksi + "YX" + e_acute);
  f.Key(Input::KI_END);
  f.Key(Input::KI_DELETE);
  f.Key(Input::KI_LEFT);
  f.Key(Input::KI_DELETE);
  CHECK(f.Value() == ksi + "YX");
}

TEST_CASE("backspace takes a letter's marks one at a time and an emoji whole") {
  Fixture f("input");
  f.Type("\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7\xe0\xa4\xbf"); // KA VIRAMA SSA I-sign
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "\xe0\xa4\x95\xe0\xa5\x8d");
  f.Type("\xe0\xa4\xa4"); // TA: a new conjunct with the KA
  CHECK(f.Value() == "\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xa4");
  f.Key(Input::KI_BACK);
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "\xe0\xa4\x95");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "");

  f.Type("e\xcc\x81"); // e, combining acute
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "e");
  f.Key(Input::KI_BACK);
  // Woman, medium skin tone, ZWJ, laptop; then 1, VS16, combining keycap.
  f.Type(
      "\xf0\x9f\x91\xa9\xf0\x9f\x8f\xbd\xe2\x80\x8d\xf0\x9f\x92\xbb"
      "1\xef\xb8\x8f\xe2\x83\xa3");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "\xf0\x9f\x91\xa9\xf0\x9f\x8f\xbd\xe2\x80\x8d\xf0\x9f\x92\xbb");
  f.Key(Input::KI_BACK);
  CHECK(f.Value() == "");
}

TEST_CASE("select all, copy, paste with the platform command modifier") {
  ClipboardSystemInterface clipboard_interface;

  for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
    // The shell installs its own system interface on initialization, so swap ours in afterwards.
    REQUIRE(TestsShell::GetContext());
    SetSystemInterface(&clipboard_interface);
    clipboard_interface.clipboard.clear();
    Fixture f("input");
    f.Type("\xe4\xbd\xa0\xe5\xa5\xbd");
    f.Key(Input::KI_A, mod);
    f.Key(Input::KI_C, mod);
    CHECK(clipboard_interface.clipboard == "\xe4\xbd\xa0\xe5\xa5\xbd");
    f.Key(Input::KI_RIGHT);
    f.Key(Input::KI_V, mod);
    CHECK(f.Value() == "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xbd\xa0\xe5\xa5\xbd");

    // Cut.
    f.Key(Input::KI_A, mod);
    f.Key(Input::KI_X, mod);
    CHECK(f.Value() == "");
    CHECK(clipboard_interface.clipboard == "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xbd\xa0\xe5\xa5\xbd");
  }
}

TEST_CASE("IME composition then commit does not block backspace") {
  REQUIRE(TestsShell::GetContext());
  CapturingTextInputHandler handler;
  Context* ime_context = CreateContext("ime", Vector2i(1024, 768), nullptr, &handler);
  REQUIRE(ime_context);
  {
    Fixture f("input", ime_context);
    REQUIRE(handler.context);

    // Simulated IME: pre-edit "ni" shown as composition, then committed as "你好".
    handler.context->SetText("ni", 0, 0);
    handler.context->SetCompositionRange(0, 2);
    handler.context->CommitComposition("\xe4\xbd\xa0\xe5\xa5\xbd");
    CHECK(f.Value() == "\xe4\xbd\xa0\xe5\xa5\xbd");

    f.Key(Input::KI_END);
    f.Key(Input::KI_BACK);
    CHECK(f.Value() == "\xe4\xbd\xa0");
    f.Key(Input::KI_BACK);
    CHECK(f.Value() == "");
  }
}

TEST_CASE("dragging a selection handle moves that end of the selection") {
  Fixture f("input");
  f.Type("hello world, hello world");
  auto* input = ui_dynamic_cast<ElementFormControlInput*>(f.control);
  REQUIRE(input);
  input->Select();
  f.context->Update();

  int start = -1, end = -1;
  input->GetSelection(&start, &end, nullptr);
  REQUIRE(start == 0);
  REQUIRE(end == 24);

  // The start handle sits at the first character: press it and drag to the right.
  const Vector2f origin = f.control->GetAbsoluteOffset(BoxArea::Content);
  f.context->ProcessMouseMove(int(origin.x) + 2, int(origin.y) + 4, 0);
  f.context->ProcessMouseButtonDown(0, 0);
  for (int dx = 10; dx <= 60; dx += 10)
    f.context->ProcessMouseMove(int(origin.x) + 2 + dx, int(origin.y) + 4, 0);
  f.context->ProcessMouseButtonUp(0, 0);

  input->GetSelection(&start, &end, nullptr);
  CHECK(start > 0);
  CHECK(end == 24);
}

TEST_CASE("a handle drag ends on release and works right after a double click") {
  Fixture f("input");
  f.Type("hello world, hello world");
  auto* input = ui_dynamic_cast<ElementFormControlInput*>(f.control);
  REQUIRE(input);
  const Vector2f origin = f.control->GetAbsoluteOffset(BoxArea::Content);
  const int y = int(origin.y) + 4;
  const auto drag = [&](int from_x, int to_x) {
    f.context->ProcessMouseMove(from_x, y, 0);
    f.context->ProcessMouseButtonDown(0, 0);
    const int step = to_x > from_x ? 10 : -10;
    for (int x = from_x + step; (to_x - x) * step >= 0; x += step)
      f.context->ProcessMouseMove(x, y, 0);
    f.context->ProcessMouseButtonUp(0, 0);
  };
  int start = -1, end = -1;

  // A double click selects a word; the start handle must then follow a drag (it used to be ignored).
  f.context->ProcessMouseMove(int(origin.x) + 10, y, 0);
  f.context->ProcessMouseButtonDown(0, 0);
  f.context->ProcessMouseButtonUp(0, 0);
  f.context->ProcessMouseButtonDown(0, 0);
  f.context->ProcessMouseButtonUp(0, 0);
  input->GetSelection(&start, &end, nullptr);
  REQUIRE(start == 0);
  REQUIRE(end == 5);
  const int old_end = end;
  drag(int(origin.x) + 2, int(origin.x) + 22);
  input->GetSelection(&start, &end, nullptr);
  CHECK(start > 0);
  CHECK(end == old_end);

  // The handle drag is over: a press far from both handles starts a new selection there instead of
  // moving the old handle.
  const int far_x = int(origin.x) + 90;
  drag(far_x, far_x + 30);
  int new_start = -1, new_end = -1;
  input->GetSelection(&new_start, &new_end, nullptr);
  CHECK(new_start >= old_end);
  CHECK(new_end > new_start);
}

TEST_CASE("a click in a scrolled textarea lands on the line under the pointer") {
  Fixture f("area");
  String value;
  for (int i = 0; i < 20; ++i)
    value += "line" + ToString(i % 10) + "\n";
  f.control->SetValue(value);
  f.context->Update();
  f.context->Render();
  auto* area = ui_dynamic_cast<ElementFormControlTextArea*>(f.control);
  REQUIRE(area);

  // Scroll to the end, as typing there does.
  f.control->SetScrollTop(f.control->GetScrollHeight());
  f.context->Update();
  const float scroll_top = f.control->GetScrollTop();
  REQUIRE(scroll_top > 0.f);

  const Vector2f origin = f.control->GetAbsoluteOffset(BoxArea::Content);
  const auto click_line_offset = [&](float dy) {
    f.context->ProcessMouseMove(int(origin.x) + 2, int(origin.y + dy), 0);
    f.context->ProcessMouseButtonDown(0, 0);
    f.context->ProcessMouseButtonUp(0, 0);
    int start = -1, end = -1;
    area->GetSelection(&start, &end, nullptr);
    return start;
  };

  // The first visible line is not the last line of the text, and a lower click lands further down.
  const int top = click_line_offset(4.f);
  const int lower = click_line_offset(60.f);
  const int last_line_start = 20 * 6;
  CHECK(top < last_line_start - 6);
  CHECK(lower > top);
}

namespace {

// Clipboard interface whose clock the test moves by hand, so pauses between keystrokes need no sleeping.
struct UndoEnv {
  ClipboardSystemInterface system;
  double now = 100.0;
  UndoEnv() {
    REQUIRE(TestsShell::GetContext());
    // The shell installs its own system interface on initialization, so swap ours in afterwards.
    SetSystemInterface(&system);
    system.SetManualTime(now);
  }
  void Wait(double seconds) {
    now += seconds;
    system.SetManualTime(now);
  }
};

const char* const CJK = "\xe4\xbd\xa0\xe5\xa5\xbd"; // 你好

constexpr int kShift = Input::KM_SHIFT;

} // namespace

TEST_CASE("undo after typing restores the empty field, redo brings the text back") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      for (char c : String("hello"))
        f.Type(String(1, c));
      CHECK(f.Value() == "hello");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
      // Nothing left to undo.
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");

      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == "hello");
      // Caret is back at the end: typing continues there.
      f.Type("!");
      CHECK(f.Value() == "hello!");
    }
}

TEST_CASE("typing is undone word by word") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      for (char c : String("one two three"))
        f.Type(String(1, c));
      CHECK(f.Value() == "one two three");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "one two");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "one");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
    }
}

TEST_CASE("a pause of more than a second starts a new undo step") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type("a");
      env.Wait(0.5);
      f.Type("b");
      env.Wait(0.9);
      f.Type("c");
      // Under a second between keystrokes: one step.
      env.Wait(1.5);
      f.Type("d");
      f.Type("e");
      CHECK(f.Value() == "abcde");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "abc");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
    }
}

TEST_CASE("moving the caret or switching between typing and deleting starts a new undo step") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type("a");
      f.Type("b");
      f.Type("c");
      f.Key(Input::KI_BACK);
      f.Key(Input::KI_BACK);
      CHECK(f.Value() == "a");
      f.Type("x");
      CHECK(f.Value() == "ax");

      f.Key(Input::KI_Z, mod); // typing x
      CHECK(f.Value() == "a");
      f.Key(Input::KI_Z, mod); // the two backspaces together
      CHECK(f.Value() == "abc");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");

      f.Key(Input::KI_Z, mod | kShift);
      f.Key(Input::KI_Z, mod | kShift);
      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == "ax");

      // Moving the caret ends the step even without a pause.
      f.Key(Input::KI_HOME);
      f.Type("1");
      f.Key(Input::KI_END);
      f.Type("2");
      CHECK(f.Value() == "1ax2");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "1ax");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "ax");
    }
}

TEST_CASE("undo after a paste removes exactly the paste") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      env.system.clipboard = "PASTED";
      Fixture f(id);
      f.Type("a");
      f.Type("b");
      f.Key(Input::KI_V, mod);
      f.Type("c");
      CHECK(f.Value() == "abPASTEDc");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "abPASTED");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "ab");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
    }
}

TEST_CASE("undo of a cut brings back the text and its selection") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type("hello world");
      f.Key(Input::KI_A, mod);
      f.Key(Input::KI_X, mod);
      CHECK(f.Value() == "");
      CHECK(env.system.clipboard == "hello world");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "hello world");
      int start = -1, end = -1;
      auto* widget_control = ui_dynamic_cast<ElementFormControlInput*>(f.control);
      auto* area_control = ui_dynamic_cast<ElementFormControlTextArea*>(f.control);
      if (widget_control)
        widget_control->GetSelection(&start, &end, nullptr);
      else
        area_control->GetSelection(&start, &end, nullptr);
      CHECK(start == 0);
      CHECK(end == 11);

      // Backspace over a selection is one step too.
      f.Key(Input::KI_BACK);
      CHECK(f.Value() == "");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "hello world");
    }
}

TEST_CASE("a new edit after undo clears redo") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type("a");
      env.Wait(2);
      f.Type("b");
      CHECK(f.Value() == "ab");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "a");

      f.Type("c");
      CHECK(f.Value() == "ac");
      // Redo is gone; the edit is on the undo list.
      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == "ac");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "a");
    }
}

TEST_CASE("ctrl+Y redoes") {
  for (const char* id : {"input", "area"}) {
    UndoEnv env;
    Fixture f(id);
    f.Type("a");
    env.Wait(2);
    f.Type("b");
    f.Key(Input::KI_Z, Input::KM_CTRL);
    CHECK(f.Value() == "a");
    f.Key(Input::KI_Y, Input::KM_CTRL);
    CHECK(f.Value() == "ab");
    f.Key(Input::KI_Z, Input::KM_META);
    f.Key(Input::KI_Z, Input::KM_META);
    CHECK(f.Value() == "");
    f.Key(Input::KI_Y, Input::KM_CTRL);
    f.Key(Input::KI_Y, Input::KM_CTRL);
    CHECK(f.Value() == "ab");
  }
}

TEST_CASE("a value set by the app clears the undo history") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type("send me");
      CHECK(f.Value() == "send me");

      // The app empties the composer after sending.
      f.control->SetValue("");
      CHECK(f.Value() == "");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == "");

      // Editing works again afterwards, and only goes back as far as the new value.
      f.Type("new");
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");

      // Same for a value replaced while redo was available.
      f.Type("a");
      env.Wait(2);
      f.Type("b");
      f.Key(Input::KI_Z, mod);
      f.control->SetValue("replaced");
      f.Key(Input::KI_Z, mod | kShift);
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "replaced");
    }
}

namespace {
// Plays the app that empties its field from the change handler, like a chat composer that sends on change.
struct ClearOnChange : public EventListener {
  ElementFormControl* control = nullptr;
  bool armed = false;
  void ProcessEvent(Event&) override {
    if (armed)
      control->SetValue("");
  }
};
} // namespace

TEST_CASE("a value cleared from a change handler is not resurrected by undo") {
  UndoEnv env;
  Fixture f("input");
  f.Type("keep");
  ClearOnChange listener;
  listener.control = f.control;
  f.control->AddEventListener(EventId::Change, &listener);

  listener.armed = true;
  f.Type("!");
  listener.armed = false;
  CHECK(f.Value() == "");

  f.Key(Input::KI_Z, Input::KM_CTRL);
  CHECK(f.Value() == "");
  f.control->RemoveEventListener(EventId::Change, &listener);
}

TEST_CASE("Chinese text round-trips through undo and redo") {
  for (const char* id : {"input", "area"})
    for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
      UndoEnv env;
      Fixture f(id);
      f.Type(CJK);
      env.Wait(2);
      f.Type(String("\xe4\xb8\x96\xe7\x95\x8c")); // 世界
      CHECK(f.Value() == String(CJK) + "\xe4\xb8\x96\xe7\x95\x8c");

      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == CJK);
      f.Key(Input::KI_Z, mod);
      CHECK(f.Value() == "");
      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == CJK);
      f.Key(Input::KI_Z, mod | kShift);
      CHECK(f.Value() == String(CJK) + "\xe4\xb8\x96\xe7\x95\x8c");

      // The caret came back after the last character.
      f.Type("!");
      CHECK(f.Value() == String(CJK) + "\xe4\xb8\x96\xe7\x95\x8c!");
    }
}

TEST_CASE("a line break in a textarea is its own undo step") {
  for (int mod : {(int)Input::KM_CTRL, (int)Input::KM_META}) {
    UndoEnv env;
    Fixture f("area");
    f.Type("a");
    f.Type("\n");
    f.Type("b");
    CHECK(f.Value() == "a\nb");
    f.Key(Input::KI_Z, mod);
    CHECK(f.Value() == "a\n");
    f.Key(Input::KI_Z, mod);
    CHECK(f.Value() == "a");
  }
}

TEST_CASE("the undo history is capped") {
  UndoEnv env;
  Fixture f("input");
  for (int i = 0; i < 150; ++i) {
    f.Type("x");
    env.Wait(2); // every character its own step
  }
  CHECK(f.Value().size() == 150);
  for (int i = 0; i < 200; ++i)
    f.Key(Input::KI_Z, Input::KM_CTRL);
  CHECK(f.Value().size() == 50);
}

TEST_CASE("undo is ignored while an IME composition is active and covers the commit as one step") {
  REQUIRE(TestsShell::GetContext());
  CapturingTextInputHandler handler;
  Context* ime_context = CreateContext("ime_undo", Vector2i(1024, 768), nullptr, &handler);
  REQUIRE(ime_context);
  {
    Fixture f("input", ime_context);
    REQUIRE(handler.context);
    f.Type("a");
    // Move on from the typing step.
    f.Key(Input::KI_END);

    handler.context->SetText("n", 1, 1);
    handler.context->SetCompositionRange(1, 2);
    handler.context->SetText("ni", 1, 2);
    handler.context->SetCompositionRange(1, 3);
    CHECK(f.Value() == "ani");
    f.Key(Input::KI_Z, Input::KM_CTRL);
    CHECK(f.Value() == "ani");

    handler.context->CommitComposition(String(CJK));
    CHECK(f.Value() == String("a") + CJK);
    f.Key(Input::KI_Z, Input::KM_CTRL);
    CHECK(f.Value() == "a");
  }
}

namespace {

// The IME editor a platform layer drives, with the focused field's context kept for checking the caret.
class TestTextInputMethodEditor : public TextInputMethodEditor {
public:
  void OnActivate(TextInputContext* c) override {
    TextInputMethodEditor::OnActivate(c);
    context = c;
  }
  void OnDestroy(TextInputContext* c) override {
    TextInputMethodEditor::OnDestroy(c);
    if (context == c)
      context = nullptr;
  }
  int Caret() const {
    int start = 0, end = 0;
    context->GetSelectionRange(start, end);
    CHECK(start == end);
    return end;
  }
  TextInputContext* context = nullptr;
};

struct CountChanges : public EventListener {
  void ProcessEvent(Event&) override { ++count; }
  int count = 0;
};

const String NIHAO = "\xe4\xbd\xa0\xe5\xa5\xbd"; // 你好

} // namespace

TEST_CASE("an IME composition shows in the field and is not reported as a change before the commit") {
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    // Each fixture shuts the shell down, contexts included.
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_compose", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    f.Type("a");
    CountChanges changes;
    f.control->AddEventListener(EventId::Change, &changes);

    ime.SetComposition("n", -1);
    ime.SetComposition("ni", -1);
    CHECK(ime.IsComposing());
    CHECK(f.Value() == "ani");
    int start = 0, end = 0;
    ime.context->GetCompositionRange(start, end);
    CHECK(start == 1);
    CHECK(end == 3);
    CHECK(ime.Caret() == 3);
    CHECK(changes.count == 0);

    f.control->RemoveEventListener(EventId::Change, &changes);
  }
}

TEST_CASE("an IME commit replaces the composition once, in an input and in a textarea") {
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    // Each fixture shuts the shell down, contexts included.
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_commit", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    f.Type("a");
    CountChanges changes;
    f.control->AddEventListener(EventId::Change, &changes);

    ime.SetComposition("ni", -1);
    ime.SetComposition("nihao", -1);
    CHECK(ime.Commit(NIHAO));
    CHECK_FALSE(ime.IsComposing());
    CHECK(f.Value() == String("a") + NIHAO);
    CHECK(changes.count == 1);
    int start = 0, end = 0;
    ime.context->GetCompositionRange(start, end);
    CHECK(start == 0);
    CHECK(end == 0);
    CHECK(ime.Caret() == 3);

    // Nothing is composed any more: the next text is ordinary typing, not a second commit.
    CHECK_FALSE(ime.Commit("x"));
    f.Type("x");
    CHECK(f.Value() == String("a") + NIHAO + "x");

    f.control->RemoveEventListener(EventId::Change, &changes);
  }
}

TEST_CASE("an empty IME composition removes it and leaves the caret where it started") {
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    // Each fixture shuts the shell down, contexts included.
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_clear", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    f.Type("ac");
    f.Key(Input::KI_LEFT);

    ime.SetComposition("ni", -1);
    CHECK(f.Value() == "anic");
    ime.SetComposition("", 0);
    CHECK_FALSE(ime.IsComposing());
    CHECK(f.Value() == "ac");
    CHECK(ime.Caret() == 1);

    // The order macOS and Windows use for a commit: the composition is cleared, then the text arrives.
    ime.SetComposition("nihao", -1);
    ime.SetComposition("", 0);
    CHECK_FALSE(ime.Commit(NIHAO));
    f.Type(NIHAO);
    CHECK(f.Value() == String("a") + NIHAO + "c");
  }
}

TEST_CASE("the caret can sit inside an IME composition") {
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    // Each fixture shuts the shell down, contexts included.
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_caret", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    f.Type("ab");
    f.Key(Input::KI_LEFT);

    ime.SetComposition("nihao", 2);
    CHECK(f.Value() == "anihaob");
    CHECK(ime.Caret() == 3);
    ime.SetComposition("nihao", 0);
    CHECK(ime.Caret() == 1);
    // Out of range means the end of the composition.
    ime.SetComposition("nihao", 99);
    CHECK(ime.Caret() == 6);

    CHECK(ime.Commit(NIHAO));
    CHECK(f.Value() == String("a") + NIHAO + "b");
    CHECK(ime.Caret() == 3);
  }
}

TEST_CASE("keys during an IME composition do not edit the committed text") {
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    // Each fixture shuts the shell down, contexts included.
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_keys", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    f.Type("ab");

    ime.SetComposition("nihao", -1);
    f.Key(Input::KI_BACK);
    f.Key(Input::KI_DELETE);
    f.Key(Input::KI_LEFT);
    f.Key(Input::KI_RETURN);
    CHECK(f.Value() == "abnihao");
    CHECK(ime.Caret() == 7);

    // The IME shortens the composition itself.
    ime.SetComposition("niha", -1);
    CHECK(f.Value() == "abniha");
    CHECK(ime.Commit(NIHAO));
    CHECK(f.Value() == String("ab") + NIHAO);

    // After the commit the keys edit again.
    f.Key(Input::KI_BACK);
    CHECK(f.Value() == "ab\xe4\xbd\xa0");
  }
}

TEST_CASE("an IME composition replaces the selection") {
  REQUIRE(TestsShell::GetContext());
  TestTextInputMethodEditor ime;
  Context* ime_context = CreateContext("ime_selection", Vector2i(1024, 768), nullptr, &ime);
  REQUIRE(ime_context);
  Fixture f("input", ime_context);
  REQUIRE(ime.context);
  f.Type("abc");
  ime.context->SetSelectionRange(1, 2);

  ime.SetComposition("ni", -1);
  CHECK(f.Value() == "anic");
  CHECK(ime.Commit(NIHAO));
  CHECK(f.Value() == String("a") + NIHAO + "c");
}

TEST_CASE("a value the app sets ends the IME composition without touching the new text") {
  REQUIRE(TestsShell::GetContext());
  TestTextInputMethodEditor ime;
  Context* ime_context = CreateContext("ime_app_value", Vector2i(1024, 768), nullptr, &ime);
  REQUIRE(ime_context);
  Fixture f("input", ime_context);
  REQUIRE(ime.context);
  f.Type("ab");
  f.Key(Input::KI_LEFT);

  ime.SetComposition("ni", -1);
  CHECK(f.Value() == "anib");
  f.control->SetValue("xyz");
  CHECK_FALSE(ime.IsComposing());
  CHECK_FALSE(ime.Commit(NIHAO));
  CHECK(f.Value() == "xyz");
}

TEST_CASE("leaving the field drops the IME composition") {
  REQUIRE(TestsShell::GetContext());
  TestTextInputMethodEditor ime;
  Context* ime_context = CreateContext("ime_blur", Vector2i(1024, 768), nullptr, &ime);
  REQUIRE(ime_context);
  Fixture f("input", ime_context);
  REQUIRE(ime.context);
  f.Type("a");

  ime.SetComposition("ni", -1);
  f.control->Blur();
  CHECK_FALSE(ime.IsComposing());
  CHECK(f.Value() == "a");
}

TEST_CASE("a field is :composing while an IME composes, so a placeholder label after it can hide") {
  REQUIRE(TestsShell::GetContext());
  TestTextInputMethodEditor ime;
  Context* ime_context = CreateContext("ime_composing_class", Vector2i(1024, 768), nullptr, &ime);
  REQUIRE(ime_context);
  // The app's pattern: the engine draws no placeholder on phones, so a label sits over the empty field.
  ElementDocument* document = ime_context->LoadDocumentFromMemory(R"(
<rml>
<head>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>
		input, textarea { display: block; width: 300px; }
		textarea { height: 100px; }
		.label { display: block; }
		input:composing ~ .label, textarea:composing ~ .label { display: none; }
	</style>
</head>
<body>
<div><input type="text" id="input"/><p class="label" id="input-label">Message</p></div>
<div><textarea id="area"></textarea><p class="label" id="area-label">Message</p></div>
</body>
</rml>
)");
  REQUIRE(document);
  document->Show();
  ime_context->Update();

  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    auto* control = ui_dynamic_cast<ElementFormControl*>(document->GetElementById(id));
    Element* label = document->GetElementById(String(id) + "-label");
    REQUIRE(control);
    REQUIRE(label);
    const auto label_hidden = [&] {
      ime_context->Update();
      return label->GetComputedValues().display() == Style::Display::None;
    };
    control->Focus();
    ime_context->Update();
    REQUIRE(ime.context);

    CHECK_FALSE(control->IsPseudoClassSet("composing"));
    CHECK_FALSE(label_hidden());

    ime.SetComposition("ni", -1);
    CHECK(control->IsPseudoClassSet("composing"));
    CHECK(label_hidden());
    ime.SetComposition("nihao", -1);
    CHECK(control->IsPseudoClassSet("composing"));

    // Committed: the field holds text now and the app's own rule (value not empty) takes over.
    CHECK(ime.Commit(NIHAO));
    CHECK_FALSE(control->IsPseudoClassSet("composing"));
    CHECK_FALSE(label_hidden());

    // A composition the IME empties again, and one the app wipes by replacing the value, end it too.
    control->SetValue("");
    ime.SetComposition("ni", -1);
    CHECK(control->IsPseudoClassSet("composing"));
    ime.SetComposition("", 0);
    CHECK_FALSE(control->IsPseudoClassSet("composing"));
    ime.SetComposition("ni", -1);
    control->SetValue("");
    CHECK_FALSE(control->IsPseudoClassSet("composing"));
    CHECK_FALSE(label_hidden());
    control->Blur();
  }
  document->Close();
  TestsShell::ShutdownShell();
}

namespace {

// The width of the caret drawn in the last render, found as the one quad in `caret-color: #f0f` (opaque magenta).
float RenderedCaretWidth(Fixture& f) {
  TestsRenderInterface* render = TestsShell::GetTestsRenderInterface();
  render->RecordCompiledVertices();
  f.control->SetProperty("caret-color", "#f0f");
  f.context->Update();
  f.context->Render();
  float width = -1.f;
  for (const Vector<Vertex>& quad : render->GetCompiledVertices()) {
    if (quad.size() != 4)
      continue;
    const ColourbPremultiplied c = quad[0].colour;
    if (c.red == 255 && c.green == 0 && c.blue == 255 && c.alpha == 255) {
      float left = quad[0].position.x, right = left;
      for (const Vertex& v : quad) {
        left = Math::Min(left, v.position.x);
        right = Math::Max(right, v.position.x);
      }
      width = right - left;
    }
  }
  render->Reset();
  f.control->RemoveProperty("caret-color");
  return width;
}

// Whether the last render drew a quad in `colour` (premultiplied), and a glyph vertex in `text` (opaque).
struct SelectionSeen {
  bool fill = false;
  bool text = false;
  /// A vertex in the fill's colour made opaque (the handles').
  bool opaque_fill = false;
};
SelectionSeen RenderedSelection(Fixture& f, ColourbPremultiplied colour, Colourb text) {
  TestsRenderInterface* render = TestsShell::GetTestsRenderInterface();
  render->RecordCompiledVertices();
  f.context->Update();
  f.context->Render();
  SelectionSeen seen;
  for (const Vector<Vertex>& mesh : render->GetCompiledVertices()) {
    for (const Vertex& v : mesh) {
      const ColourbPremultiplied c = v.colour;
      if (mesh.size() == 4 && c.red == colour.red && c.green == colour.green && c.blue == colour.blue &&
          c.alpha == colour.alpha)
        seen.fill = true;
      if (c.red == text.red && c.green == text.green && c.blue == text.blue && c.alpha == 255)
        seen.text = true;
      if (colour.alpha > 0 && c.alpha == 255 && c.red == colour.red * 255 / colour.alpha &&
          c.green == colour.green * 255 / colour.alpha && c.blue == colour.blue * 255 / colour.alpha)
        seen.opaque_fill = true;
    }
  }
  render->Reset();
  return seen;
}

// A selection handle as drawn: its bar's left, top and bottom, and its knob's centre.
struct DrawnHandle {
  float bar_left = 0.f;
  float bar_top = 0.f;
  float bar_bottom = 0.f;
  Vector2f knob;
};
// The handles in the last render, drawn in opaque green (a `#00ff0080` selection made opaque). Each is one mesh: the
// bar (a quad), then the knob (its centre first).
Vector<DrawnHandle> RenderedHandles(Fixture& f) {
  Vector<DrawnHandle> handles;
  TestsRenderInterface* render = TestsShell::GetTestsRenderInterface();
  render->RecordCompiledVertices();
  f.context->Update();
  f.context->Render();
  for (const Vector<Vertex>& mesh : render->GetCompiledVertices()) {
    if (mesh.size() != 4 + 17)
      continue;
    const ColourbPremultiplied c = mesh[0].colour;
    if (c.red != 0 || c.green != 255 || c.blue != 0 || c.alpha != 255)
      continue;
    DrawnHandle handle;
    handle.bar_left = Math::Min(Math::Min(mesh[0].position.x, mesh[1].position.x), mesh[2].position.x);
    handle.bar_top = Math::Min(Math::Min(mesh[0].position.y, mesh[1].position.y), mesh[2].position.y);
    handle.bar_bottom = Math::Max(Math::Max(mesh[0].position.y, mesh[1].position.y), mesh[2].position.y);
    handle.knob = mesh[4].position;
    handles.push_back(handle);
  }
  render->Reset();
  return handles;
}

// Fields whose selection is `#00ff0080` (handles opaque green) and whose textarea has 20px lines, no padding or border.
String HandleTestRml() {
  String rml = text_input_doc_rml;
  rml.insert(rml.find("\t</style>"),
             "input selection, textarea selection { background-color: #00ff0080; }\n"
             "textarea { line-height: 20px; padding: 0; border-width: 0; }\n");
  return rml;
}

} // namespace

TEST_CASE("a field's selection takes its colours from the style sheet's `selection` rule") {
  String styled_rml = text_input_doc_rml;
  const String rule = "input selection, textarea selection { background-color: #00ff0080; color: #0000ff; }\n";
  styled_rml.insert(styled_rml.find("\t</style>"), rule);
  for (const char* id : {"input", "area"}) {
    for (const bool styled : {false, true}) {
      Fixture f(id, nullptr, styled ? styled_rml : text_input_doc_rml);
      f.control->SetProperty("color", "#ff0000");
      f.control->SetValue("hello world");
      f.context->Update();
      if (auto* input = ui_dynamic_cast<ElementFormControlInput*>(f.control))
        input->SetSelectionRange(0, 5);
      else
        ui_dynamic_cast<ElementFormControlTextArea*>(f.control)->SetSelectionRange(0, 5);

      // With the rule: its translucent fill, and the text in its colour. Without: the field's red inverted.
      const SelectionSeen seen =
          styled ? RenderedSelection(f, Colourb(0, 255, 0, 128).ToPremultiplied(), Colourb(0, 0, 255))
                 : RenderedSelection(f, Colourb(255, 0, 0, 255).ToPremultiplied(), Colourb(0, 255, 255));
      CAPTURE(id);
      CAPTURE(styled);
      CHECK(seen.fill);
      CHECK(seen.text);
      // The handles are the fill's colour, opaque: a translucent tint still gets handles that show.
      CHECK(seen.opaque_fill);
    }
  }
}

TEST_CASE("a field's selection handles are shaped as on iOS: a bar down the line, the start's knob above it") {
  Fixture f("area", nullptr, HandleTestRml());
  f.control->SetValue("hello world\nsecond line\nthird line");
  f.context->Update();
  // From the middle of the first line to the middle of the second.
  ui_dynamic_cast<ElementFormControlTextArea*>(f.control)->SetSelectionRange(6, 18);

  const Vector<DrawnHandle> handles = RenderedHandles(f);
  REQUIRE(handles.size() == 2);
  const DrawnHandle& start = handles[0].bar_top < handles[1].bar_top ? handles[0] : handles[1];
  const DrawnHandle& end = handles[0].bar_top < handles[1].bar_top ? handles[1] : handles[0];
  const float top = f.control->GetAbsoluteOffset(BoxArea::Content).y;
  // The start stands on the first line, its knob above it; the end on the second, its knob below it.
  CHECK(start.bar_top == doctest::Approx(top));
  CHECK(start.bar_bottom - start.bar_top == doctest::Approx(20.f));
  CHECK(start.knob.y < start.bar_top);
  CHECK(end.bar_top == doctest::Approx(top + 20.f));
  CHECK(end.bar_bottom - end.bar_top == doctest::Approx(20.f));
  CHECK(end.knob.y > end.bar_bottom);

  // A press on the end's knob, below the line, takes that handle: a drag to the right moves the end only.
  const Vector2i knob(int(end.knob.x), int(end.knob.y));
  f.context->ProcessMouseMove(knob.x, knob.y, 0);
  f.context->ProcessMouseButtonDown(0, 0);
  for (int dx = 10; dx <= 40; dx += 10)
    f.context->ProcessMouseMove(knob.x + dx, knob.y, 0);
  f.context->ProcessMouseButtonUp(0, 0);
  int selection_start = -1, selection_end = -1;
  ui_dynamic_cast<ElementFormControlTextArea*>(f.control)->GetSelection(&selection_start, &selection_end, nullptr);
  CHECK(selection_start == 6);
  CHECK(selection_end > 18);
}

TEST_CASE("a selection that starts at a line's first character has its start handle there, not at the line above") {
  Fixture f("area", nullptr, HandleTestRml());
  auto* area = ui_dynamic_cast<ElementFormControlTextArea*>(f.control);
  const Vector2f content = f.control->GetAbsoluteOffset(BoxArea::Content);
  // After a line break: the start of the second line.
  area->SetValue("hello world\nsecond line");
  f.context->Update();
  area->SetSelectionRange(12, 18);
  Vector<DrawnHandle> handles = RenderedHandles(f);
  REQUIRE(handles.size() == 2);
  const DrawnHandle* start = handles[0].knob.y < handles[1].knob.y ? &handles[0] : &handles[1];
  CHECK(start->bar_top == doctest::Approx(content.y + 20.f));
  CHECK(start->bar_left < content.x + 2.f);

  // After a soft wrap: as the start moves along a text that wraps, the first start on the second line is at its
  // left edge (the line above's end is the same index, and the start handle belongs to the new line).
  String words;
  for (int i = 0; i < 12; ++i)
    words += "word ";
  area->SetValue(words);
  f.context->Update();
  bool wrapped = false;
  for (int begin = 1; begin < int(words.size()) - 1 && !wrapped; ++begin) {
    area->SetSelectionRange(begin, int(words.size()));
    handles = RenderedHandles(f);
    REQUIRE(handles.size() == 2);
    start = handles[0].knob.y < handles[1].knob.y ? &handles[0] : &handles[1];
    if (start->bar_top > content.y + 10.f) {
      wrapped = true;
      CAPTURE(begin);
      CHECK(start->bar_left < content.x + 2.f);
    }
  }
  CHECK(wrapped);
}

TEST_CASE("caret-width sets the caret's width, in whole pixels, inherited, 1dp by default") {
  for (const char* id : {"input", "area"}) {
    Fixture f(id);
    CHECK(RenderedCaretWidth(f) == 1.f);

    f.control->SetProperty("caret-width", "3px");
    CHECK(RenderedCaretWidth(f) == 3.f);

    f.control->SetProperty("caret-width", "2.4px");
    CHECK(RenderedCaretWidth(f) == 2.f);

    f.control->RemoveProperty("caret-width");
    f.document->SetProperty("caret-width", "2dp");
    f.context->SetDensityIndependentPixelRatio(2.f);
    CHECK(RenderedCaretWidth(f) == 4.f);
    f.context->SetDensityIndependentPixelRatio(1.f);
    f.document->RemoveProperty("caret-width");
  }
}

TEST_SUITE_END();

TEST_CASE("WidgetTextInput.textarea_max_rows_grows_with_text") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);
  ElementDocument* document = context->LoadDocumentFromMemory(R"(
<rml>
<head>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>
		textarea { display: block; width: 300px; line-height: 20px; padding: 0; border-width: 0; }
	</style>
</head>
<body>
<textarea id="grow" rows="2" max-rows="6"></textarea>
<textarea id="fixed" rows="2"></textarea>
</body>
</rml>
)");
  REQUIRE(document);
  document->Show();

  auto* grow = ui_dynamic_cast<ElementFormControl*>(document->GetElementById("grow"));
  auto* fixed = ui_dynamic_cast<ElementFormControl*>(document->GetElementById("fixed"));
  REQUIRE(grow);
  REQUIRE(fixed);

  auto height_with = [&](ElementFormControl* control, const String& value) {
    control->SetValue(value);
    // One update notices the new line count, the next lays out with it.
    for (int i = 0; i < 3; i++) {
      context->Update();
      context->Render();
    }
    return control->GetClientHeight();
  };

  CHECK(height_with(grow, "") == doctest::Approx(40.f));
  CHECK(height_with(grow, "a\nb") == doctest::Approx(40.f));
  CHECK(height_with(grow, "a\nb\nc\nd") == doctest::Approx(80.f));
  CHECK(height_with(grow, "1\n2\n3\n4\n5\n6\n7\n8\n9") == doctest::Approx(120.f));
  CHECK(height_with(grow, "a\nb\nc") == doctest::Approx(60.f));
  CHECK(height_with(grow, "") == doctest::Approx(40.f));

  // Without max-rows the height stays at 'rows'.
  CHECK(height_with(fixed, "1\n2\n3\n4\n5") == doctest::Approx(40.f));

  document->Close();
  TestsShell::ShutdownShell();
}

namespace {

// Records what the platform is asked to do with the on-screen keyboard.
class KeyboardSystemInterface : public TestsSystemInterface {
public:
  void ActivateKeyboard(Vector2f /*caret_position*/, float /*line_height*/, KeyboardType keyboard_type) override {
    active = true;
    type = keyboard_type;
  }
  void DeactivateKeyboard() override {
    active = false;
    ++deactivations;
  }
  bool active = false;
  KeyboardType type = KeyboardType::Text;
  int deactivations = 0;
};

} // namespace

TEST_CASE("the on-screen keyboard stays up when the focus moves from one text field to the next") {
  // iPhone (TODO #84/#100): typing a PIN and tapping the confirm field closed the keyboard. The first field's blur
  // stopped text input and the second field's focus started it again in the same call; UIKit dismissed the keyboard.
  KeyboardSystemInterface system;
  Context* context = TestsShell::GetContext();
  REQUIRE(context);
  // The shell installs its own system interface on initialization, so swap ours in afterwards.
  SetSystemInterface(&system);

  ElementDocument* document = context->LoadDocumentFromMemory(R"(
<rml>
<head>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>input, textarea, button { display: block; width: 300px; }</style>
</head>
<body>
<input type="password" id="pin"/>
<input type="password" id="confirm"/>
<textarea id="note"></textarea>
<input type="text" id="name"/>
<input type="checkbox" id="check"/>
<button id="ok">OK</button>
</body>
</rml>
)");
  REQUIRE(document);
  document->Show();
  context->Update();
  context->Render();

  Element* pin = document->GetElementById("pin");
  REQUIRE(pin->Focus());
  CHECK(system.active);
  CHECK(system.type == KeyboardType::Password);
  context->ProcessTextInput("1234");

  REQUIRE(document->GetElementById("confirm")->Focus());
  CHECK(system.active);
  CHECK(system.type == KeyboardType::Password);
  CHECK(system.deactivations == 0);

  // A text field asks for the ordinary keyboard; the platform switches the type (SystemInterface_SDL restarts text
  // input only when the type changes).
  REQUIRE(document->GetElementById("note")->Focus());
  CHECK(system.active);
  CHECK(system.type == KeyboardType::Text);
  CHECK(system.deactivations == 0);
  REQUIRE(document->GetElementById("name")->Focus());
  CHECK(system.type == KeyboardType::Text);
  REQUIRE(pin->Focus());
  CHECK(system.type == KeyboardType::Password);
  CHECK(system.deactivations == 0);

  // Leaving the text fields for a control that takes no typing closes the keyboard.
  REQUIRE(document->GetElementById("check")->Focus());
  CHECK_FALSE(system.active);
  CHECK(system.deactivations == 1);

  REQUIRE(pin->Focus());
  CHECK(system.active);
  REQUIRE(document->GetElementById("ok")->Focus());
  CHECK_FALSE(system.active);

  // A blur with nowhere text-editing to go (the app's own Blur()) closes it too.
  REQUIRE(pin->Focus());
  pin->Blur();
  CHECK_FALSE(system.active);

  document->Close();
  TestsShell::ShutdownShell();
}

TEST_CASE("a value set from outside keeps the caret on a whole character, so the next text does not split one") {
  // "群xy聊" with the caret after y (byte 5); the app then sets "群聊", where byte 5 is inside 聊.
  const String QUN = "\xe7\xbe\xa4", LIAO = "\xe8\x81\x8a", COMMA = "\xef\xbc\x8c"; // 群 聊 ，
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    Fixture f(id);
    f.Type(QUN + "xy" + LIAO);
    f.Key(Input::KI_LEFT);
    f.control->SetValue(QUN + LIAO);
    f.Type(COMMA);
    CHECK(f.Value() == QUN + COMMA + LIAO);

    // The same for a selection whose ends fall inside a character.
    f.control->SetValue(QUN + "xy" + LIAO + "z");
    f.Key(Input::KI_END);
    f.Key(Input::KI_LEFT);
    f.Key(Input::KI_LEFT, Input::KM_SHIFT);
    f.Key(Input::KI_LEFT, Input::KM_SHIFT); // "y聊" selected, bytes 4 to 8
    f.control->SetValue(QUN + LIAO + LIAO + "z");
    f.Type("w");
    for (size_t i = 0; i < f.Value().size();) {
      const unsigned char lead = (unsigned char)f.Value()[i];
      REQUIRE((lead & 0xC0) != 0x80);
      i += lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    }
  }
}

TEST_CASE("the data model catching up with the committed text does not end an IME composition") {
  // A commit and the next syllable's composition can arrive before the data model updates (one event batch on a
  // phone). The model then writes back the committed text, which lacks the composition shown in the field.
  REQUIRE(TestsShell::GetContext());
  TestTextInputMethodEditor ime;
  Context* ime_context = CreateContext("ime_data_value", Vector2i(1024, 768), nullptr, &ime);
  REQUIRE(ime_context);
  const String QUN = "\xe7\xbe\xa4", LIAO = "\xe8\x81\x8a", NI = "\xe4\xbd\xa0", HA = "\xe5\x93\x88";
  String title = QUN + LIAO;
  {
    DataModelConstructor constructor = ime_context->CreateDataModel("group");
    REQUIRE(constructor);
    constructor.Bind("title", &title);
  }
  ElementDocument* document = ime_context->LoadDocumentFromMemory(R"(
<rml>
<head>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<link type="text/rcss" href="/assets/invader.rcss"/>
	<style>input { display: block; width: 300px; }</style>
</head>
<body><div data-model="group"><label><span>Name</span><input type="text" id="name" data-value="title"/></label></div></body>
</rml>
)");
  REQUIRE(document);
  document->Show();
  ime_context->Update();
  ime_context->Render();
  auto* control = ui_dynamic_cast<ElementFormControl*>(document->GetElementById("name"));
  REQUIRE(control);
  control->Focus();
  ime_context->ProcessKeyDown(Input::KI_HOME, 0);
  ime_context->ProcessKeyDown(Input::KI_RIGHT, 0);
  ime_context->Update();

  // 你 is committed the way SDL reports it (the composition cleared, then the text), and "h" starts the next one.
  ime.SetComposition("ni", -1);
  ime.SetComposition("", 0);
  ime_context->ProcessTextInput(NI);
  ime.SetComposition("h", -1);
  ime_context->Update();
  CHECK(title == QUN + NI + LIAO);
  CHECK(ime.IsComposing());
  CHECK(control->GetValue() == QUN + NI + "h" + LIAO);

  ime.SetComposition("ha", -1);
  CHECK(control->GetValue() == QUN + NI + "ha" + LIAO);
  ime.SetComposition("", 0);
  ime_context->ProcessTextInput(HA);
  ime_context->Update();
  CHECK(control->GetValue() == QUN + NI + HA + LIAO);
  CHECK(title == control->GetValue());

  // A different value from the app still ends the composition.
  ime.SetComposition("x", -1);
  title = "abc";
  ime_context->GetDataModel("group").GetModelHandle().DirtyVariable("title");
  ime_context->Update();
  CHECK_FALSE(ime.IsComposing());
  CHECK(control->GetValue() == "abc");

  document->Close();
  TestsShell::ShutdownShell();
}

namespace {

// True when the bytes are whole UTF-8 characters: no continuation byte without its lead, no lead cut short.
bool IsWholeUtf8(const String& s) {
  for (size_t i = 0; i < s.size();) {
    const unsigned char lead = (unsigned char)s[i];
    const size_t length = lead < 0x80             ? 1
                          : (lead & 0xE0) == 0xC0 ? 2
                          : (lead & 0xF0) == 0xE0 ? 3
                          : (lead & 0xF8) == 0xF0 ? 4
                                                  : 0;
    if (length == 0 || i + length > s.size())
      return false;
    for (size_t k = 1; k < length; ++k)
      if (((unsigned char)s[i + k] & 0xC0) != 0x80)
        return false;
    i += length;
  }
  return true;
}

} // namespace

TEST_CASE("no sequence of edits splits a character of mixed Latin, CJK and emoji text") {
  // Garbled glyphs on iPhone came from a CJK character cut in half by an insert at a byte inside it. Random typing,
  // deleting, caret and selection moves, taps, IME compositions and values set from outside must keep whole characters.
  const String tokens[] = {"a",
                           "Z",
                           " ",
                           "\xe4\xbd\xa0",
                           "\xe5\xa5\xbd",
                           "\xef\xbc\x8c",
                           "\xc3\xa9",
                           "\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd",
                           "\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3",
                           "e\xcc\x81",
                           "\n"};
  const Input::KeyIdentifier keys[] = {Input::KI_BACK, Input::KI_DELETE, Input::KI_LEFT, Input::KI_RIGHT,
                                       Input::KI_UP,   Input::KI_DOWN,   Input::KI_HOME, Input::KI_END};
  TestTextInputMethodEditor ime;
  for (const char* id : {"input", "area"}) {
    CAPTURE(id);
    REQUIRE(TestsShell::GetContext());
    Context* ime_context = CreateContext("ime_fuzz", Vector2i(1024, 768), nullptr, &ime);
    REQUIRE(ime_context);
    Fixture f(id, ime_context);
    REQUIRE(ime.context);
    std::mt19937 random(20261106);
    const auto pick = [&](int n) { return (int)(random() % (unsigned)n); };
    const auto token = [&] { return tokens[pick((int)(sizeof(tokens) / sizeof(tokens[0])))]; };
    f.Type("ab\xe7\xbe\xa4\xe8\x81\x8a\xf0\x9f\x91\x8d");

    for (int step = 0; step < 400; ++step) {
      CAPTURE(step);
      switch (pick(8)) {
        case 0:
          f.Type(token());
          break;
        case 1:
          f.Key(keys[pick(8)], pick(3) == 0 ? Input::KM_SHIFT : 0);
          break;
        case 2:
          f.Key(Input::KI_A, Input::KM_CTRL);
          break;
        case 3: {
          // A tap somewhere in the field.
          const Vector2f origin = f.control->GetAbsoluteOffset(BoxArea::Content);
          f.context->ProcessMouseMove(int(origin.x) + pick(300), int(origin.y) + pick(40), 0);
          f.context->ProcessMouseButtonDown(0, 0);
          f.context->ProcessMouseButtonUp(0, 0);
          break;
        }
        case 4: {
          // The app sets a value: the current one with a few bytes cut from the front, re-aligned to whole
          // characters (as a bound value that lost some text would), or a fresh token string.
          String value = f.Value();
          size_t cut = value.empty() ? 0 : (size_t)pick((int)value.size());
          while (cut < value.size() && ((unsigned char)value[cut] & 0xC0) == 0x80)
            ++cut;
          f.control->SetValue(pick(2) ? value.substr(cut) : token() + token());
          break;
        }
        case 5:
          ime.SetComposition(pick(2) ? String("ni") : token(), pick(4) - 1);
          break;
        case 6:
          ime.Commit(token());
          break;
        case 7:
          ime.SetComposition("", 0);
          break;
      }
      f.context->Update();
      REQUIRE(IsWholeUtf8(f.Value()));
    }
  }
}
