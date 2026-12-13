#include "TestsInterface.h"
#include "TestsShell.h"
#include <ui/core/Core.h>
#include <ui/dom/Context.h>
#include <ui/dom/Element.h>
#include <ui/dom/ElementDocument.h>
#include <doctest.h>

using namespace ui;

// Scrolling panes, nested, one removed on its own and the rest with their document.
static const String scrollbar_teardown_doc_rml = R"(
<rml>
<head>
	<title>Test</title>
	<style>
		body { margin: 0; }
		div { display: block; }
		.pane { width: 200px; height: 100px; overflow: scroll; }
		.tall { height: 400px; }
		scrollbarvertical { width: 12px; }
		scrollbarhorizontal { height: 12px; }
		slidertrack { background: #888; }
		sliderbar { min-height: 20px; background: #fff; }
	</style>
</head>
<body>
<div id="outer" class="pane"><div class="tall"><div id="inner" class="pane"><div class="tall"/></div></div></div>
<div id="alone" class="pane"><div class="tall"/></div>
</body>
</rml>
)";

// An element's scrollbar widgets detach from the scrollbar's elements (bar, track, arrows), which are the element's
// own children: they must go before those children do (an ASan build caught a read of a freed element's listeners).
TEST_CASE("scrollbar_teardown.panes_with_scrollbars_are_destroyed_cleanly") {
  for (int round = 0; round < 3; ++round) {
    Context* context = TestsShell::GetContext();
    REQUIRE(context);
    ElementDocument* document = context->LoadDocumentFromMemory(scrollbar_teardown_doc_rml);
    REQUIRE(document);
    document->Show();
    context->Update();
    context->Render();

    Element* alone = document->GetElementById("alone");
    REQUIRE(alone);
    CHECK(alone->Scroll().GetScrollbar(ElementScroll::VERTICAL) != nullptr);
    alone->GetParentNode()->RemoveChild(alone);
    context->Update();

    document->Close();
    TestsShell::ShutdownShell();
  }
}
