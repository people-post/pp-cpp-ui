# Agent guide for pp-cpp-ui

Read the [common agent guide](https://github.com/people-post/pp-specs/blob/main/agents/COMMON.md) first. This file adds
what is specific to this repository.

## What this repository is

pp's UI engine (RmlUi-derived, `namespace ui`, headers under `include/ui/`) with FreeType, HarfBuzz and LunaSVG, and
its SDL3 + OpenGL 3 platform backend and renderer (`pp::ui_backend`). It owns documents, styles, layout, widgets,
fonts and drawing. An app's window host, mobile GL lifecycle, views, themes and fonts stay in the app.

## What it builds on

pp-cpp-sdl (SDL3 and SDL_image with pp's patches, for the backend) and pp-cpp-third-party (zlib for FreeType and
libpng), pinned in `cmake/PpPins.cmake`; `cmake/PpFetchPin.cmake` is pp-cpp-common's copy. FreeType, HarfBuzz,
LunaSVG and libpng are vendored in `third_party/`.

## Docs

- [README.md](README.md): the layout, the targets, building, consuming, warnings.
- [docs/SRC_LAYOUT.md](docs/SRC_LAYOUT.md) and [docs/ADR_002_MODULE_DEPENDENCIES.md](docs/ADR_002_MODULE_DEPENDENCIES.md):
  the modules and which may use which. Read them before moving code between modules.
- [docs/PROVENANCE.md](docs/PROVENANCE.md): where the engine came from, and its license.
- [docs/BUILD.md](docs/BUILD.md): adding it to another project.

## Build, test and checks

```bash
cmake -S . -B build && cmake --build build --target pp_ui_backend ui_unit_tests
ctest --test-dir build --output-on-failure
./scripts/check_format.sh                   # clang-format 23.1.5; --fix to format
./scripts/check_common_cmake_copies.sh      # PpFetchPin.cmake matches pp-cpp-common at its pin
python3 scripts/check_sdl_includes.py       # SDL only in the platform backend
python3 scripts/check_module_deps.py        # module edges (docs/ADR_002_MODULE_DEPENDENCIES.md)
```

CI builds and tests Linux, Windows and macOS, compiles Android and iOS, runs the unit tests under ASan and UBSan, and
builds a consumer (`cmake/consumers/`).

## Rules here

- **Warnings are errors** on first-party targets (`-Wall -Wextra`, `/W4`; `cmake/PpUiWarnings.cmake`).
- **The engine is SDL-free.** Only `include/ui/platform/`, `src/platform/` and the tests' reference backend include
  SDL; `check_sdl_includes.py` fails on anything else.
- **Element lifetimes:** an element's children, scrollbars and listeners are released before the element's memory goes
  (`Element::ReleaseChildren`). New code that keeps a pointer to an element or a widget gets a sanitizer run; the
  sanitizer job catches what a Release build hides.
- **Tests** live beside their module (`src/<module>/tests/*_test.cpp`, registered in the module's CMake file); the
  shared harness is `tests/`. They use a dummy render interface and open no window.
- **Vendored libraries** keep their own options and formatting; a change to one records its reason and upstream source.

## Common tasks

| Task | Where to look |
|------|---------------|
| Fix or extend the engine | `src/<module>/`, `include/ui/<module>/`, a test in `src/<module>/tests/` |
| Change the SDL / GL backend | `src/platform/`, `src/render/`, `include/ui/platform/` |
| Move code between modules | [docs/SRC_LAYOUT.md](docs/SRC_LAYOUT.md), `scripts/check_module_deps.py` |
| Change what a consumer sees | `CMakeLists.txt`, [docs/BUILD.md](docs/BUILD.md), `cmake/consumers/` |
| Release | README: version bump last, tag the green merge commit |
