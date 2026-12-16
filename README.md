# pp-cpp-ui

Shared C++ UI stack for People Post apps: a UI engine derived from RmlUi 6.2 (a hard fork that pp renamed and keeps
changing), FreeType / HarfBuzz / LunaSVG, and an SDL3 + OpenGL3 backend.

## Layout

See [docs/SRC_LAYOUT.md](docs/SRC_LAYOUT.md), [docs/ADR_001_FIRST_PARTY_LAYOUT.md](docs/ADR_001_FIRST_PARTY_LAYOUT.md),
and [docs/ADR_002_MODULE_DEPENDENCIES.md](docs/ADR_002_MODULE_DEPENDENCIES.md).

```text
include/ui/        Engine + backend public API (`#include <ui/dom/…>`, `namespace ui`)
src/
  base style layout dom font xml data paint widgets core
  svg debugger platform render
  <module>/tests/  Module unit tests (`*_test.cpp`)
third_party/       freetype, harfbuzz, lunasvg, libpng
                   (SDL3 and SDL3_image: pp-cpp-sdl; zlib: pp-cpp-third-party; both pinned in cmake/PpPins.cmake)
tests/             Runner + harness, fixtures, visual/bench, support
```

### CMake targets

| Target | Alias | Role |
|--------|-------|------|
| `ui_core` | `ui::core` | UI engine core (+ SVG / HarfBuzz) |
| `ui_debugger` | `ui::debugger` | Debugger |
| `ui_engine` | `ui::engine` | INTERFACE → core (+ debugger when enabled) |
| `pp_ui_core` | `pp::ui_core` | INTERFACE → core + `include/` |
| `pp_ui_backend` | `pp::ui_backend` | STATIC SDL/GL3 platform + renderer |
| `pp_ui` | `pp::ui` | INTERFACE umbrella (`ui_core` + `backend`) |

Also provides vendored `Freetype::Freetype`, `harfbuzz::harfbuzz`, `lunasvg::lunasvg` (skipped when a parent already
defined those targets). `SDL3::SDL3` and `SDL3_image::SDL3_image` come from pp-cpp-sdl, at its pin.

**Not included** (stay in the app): product window host, mobile GL lifecycle, call video
tiles, text loupe, touch-sim overlay, ShellHost/presenters, themes/views, fonts, emoji.

## Build

```bash
cmake -S . -B build
cmake --build build --target pp_ui_backend ui_unit_tests
ctest --test-dir build --output-on-failure
```

Tests are on as the top-level project (`PP_UI_BUILD_TESTS`), off inside another project's build. With tests on, the engine unit suite uses the SDL_GL3 reference harness (not the product
backend). Unit tests default to a dummy render interface and do not open a window.

Linux needs X11 + OpenGL (+ Pulse/ALSA recommended for SDL audio drivers).

Warnings are errors on first-party targets — the engine modules, the SDL / GL3 backend, the tests —
with these flags (`cmake/PpUiWarnings.cmake`): `-Wall -Wextra` on GCC / Clang, `/W4`
on MSVC. `-DPP_UI_WARNINGS_AS_ERRORS=OFF` keeps them warnings (e.g. a new compiler); a consumer
can set it from its own policy. `third_party/` keeps its own options.

## Consume (FetchContent)

Pin a **release tag cut from `main`**:

```cmake
include(FetchContent)
FetchContent_Declare(
  pp_cpp_ui
  GIT_REPOSITORY https://github.com/people-post/pp-cpp-ui.git
  GIT_TAG v0.9.3
)
FetchContent_MakeAvailable(pp_cpp_ui)
target_link_libraries(your_target PUBLIC pp_ui)
# Paths: PP_LIB_UI_ROOT / PP_LIB_UI_INCLUDE
# SDL: PP_UI_SDL3_TARGET / PP_UI_SDL3_IMAGE_TARGET
```

```cpp
#include <ui/core/Core.h>
using namespace ui;  // or qualify ui::
```

For a local sibling checkout (`../pp-cpp-ui`), pass `-DPP_CPP_UI_SOURCE_DIR=...`. What a consumer needs, the settings it
may set first, and what this repository publishes: [docs/BUILD.md](docs/BUILD.md).

Release flow: land on `main` (the only branch; there is no `develop`) → tag `vX.Y.Z` on `main`.
A release bumps the version (`project(... VERSION ...)` in `CMakeLists.txt`) as the last commit of
the feature PR (`release: vX.Y.Z` or `chore: vX.Y.Z`), not in a separate PR; the merge commit is
tagged once every check of that PR has passed.

## Provenance

The engine is a hard fork of RmlUi 6.2, renamed and restructured by pp and changed since; it remains RmlUi's authors'
work, under their MIT notice ([docs/RMLUI_LICENSE.txt](docs/RMLUI_LICENSE.txt)), as well as pp's. pp maintains it here
and does not track upstream releases. See [docs/PROVENANCE.md](docs/PROVENANCE.md).

[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists every third-party component this repository carries (the
engine's origin, the libraries in `third_party/`, the containers, fonts and GL loader in `src/`, and what only the tests
use), with each one's licence and what pp changed; `scripts/check_third_party_notices.py` keeps it in step with
`third_party/UPSTREAM.json` (pp-specs cpp-source-layout CS023).

## Formatting

Every first-party C/C++ source is formatted with [`.clang-format`](.clang-format) by exactly clang-format 23.1.5 (`pip install clang-format==23.1.5`; other versions format differently). Run `./scripts/check_format.sh --fix` before committing; CI fails on an unformatted file. Vendored code is left as it came.
