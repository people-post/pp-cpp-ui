#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <doctest.h>

using namespace ui;

// Two views of one screen, one shown: a click handler swaps them by setting `display` on each.
static const String display_swap_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<style>
		body { margin: 0; }
		div { display: block; width: 100px; height: 100px; }
		#b { display: none; }
	</style>
</head>
<body>
<div id="a"/>
<div id="b"/>
</body>
</rml>
)";

// SetProperty("display", …) makes an element visible at once, while its computed display changes only at the next
// update. A hit test in between (the click that swapped the views) rebuilds the stacking context: it must skip an
// element whose display is still none there (a Debug build asserted), and the update must then bring the shown view in.
TEST_CASE("display_swap.stacking_context_between_set_property_and_update") {
  Context* context = TestsShell::GetContext();
  REQUIRE(context);

  ElementDocument* document = context->LoadDocumentFromMemory(display_swap_doc_rml);
  REQUIRE(document);
  document->Show();
  context->Update();
  context->Render();

  Element* a = document->GetElementById("a");
  Element* b = document->GetElementById("b");
  const Vector2f inside(50.f, 50.f);
  CHECK(context->GetElementAtPoint(inside) == a);

  for (int round = 0; round < 2; ++round) {
    Element* shown = (round == 0 ? a : b);
    Element* hidden = (round == 0 ? b : a);
    shown->SetProperty("display", "none");
    hidden->SetProperty("display", "block");

    // Before the next update, as in the click handler itself.
    context->GetElementAtPoint(inside);

    context->Update();
    context->Render();
    CHECK(context->GetElementAtPoint(inside) == hidden);
    CHECK_FALSE(shown->IsVisible());
    CHECK(hidden->IsVisible());
  }

  document->Close();
  TestsShell::ShutdownShell();
}
