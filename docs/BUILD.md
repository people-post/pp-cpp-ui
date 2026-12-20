# Building pp-cpp-ui

## On its own

```bash
cmake -S . -B build
cmake --build build --target pp_ui_backend ui_unit_tests
ctest --test-dir build --output-on-failure
```

As the top-level project it builds its tests (`PP_UI_BUILD_TESTS`, on by default there). Linux needs the X11 and
OpenGL development headers (pp-cpp-sdl's README lists them).

## Inside another project

Add the repository's root at a release tag (`pp_pin` + `pp_pin_make_available`, `FetchContent` or `add_subdirectory`)
and link `pp::ui` (or `pp::ui_core` and `pp::ui_backend`).

What it needs and what it reads:

- **CMake** 3.24 or newer. **Languages:** C and C++ (and Objective-C++ on Apple systems, for SDL). **C++20.**
- **Pins** ([`cmake/PpPins.cmake`](../cmake/PpPins.cmake)): pp-cpp-sdl (SDL3, SDL3_image) and pp-cpp-third-party
  (zlib). A build that pinned them first keeps its own tags.
- **SDL** is pp-cpp-sdl's, with pp's patches. A build that added pp-cpp-sdl itself (with SDL's options set its own
  way, e.g. `SDL_RENDER ON`) keeps it; any other SDL3 stops the configure.
- **Libraries the build may already have:** zlib (`ZLIB::ZLIB`, `zlib`, `zlibstatic`), libpng (`png_static`, `png`),
  FreeType (`Freetype::Freetype`, `freetype`), HarfBuzz (`harfbuzz`, `harfbuzz::harfbuzz`) and LunaSVG (`lunasvg`):
  each is used as it is, else this repository's. Their `find_package(ZLIB)` and `find_package(PNG)` land on the
  build's zlib and this libpng (`CMAKE_FIND_PACKAGE_REDIRECTS_DIR`), never a system copy.
- **Settings:** each library's options (`FT_*`, `PNG_*`, `HB_*`, `LUNASVG_*`) and the engine's (`UI_*`) are plain
  variables in this repository's folders; a library option the consumer set first wins. Nothing is forced into the
  consumer's cache, and no definition is set directory-wide.
- **LunaSVG's fonts:** it is built with `LUNASVG_DISABLE_LOAD_SYSTEM_FONTS` ON, so it never scans the system's font
  folders: an svg's text draws only in the faces the program adds (`lunasvg_add_font_face_from_data` or
  `_from_file`), the same on every machine. A consumer that wants the scan sets the option OFF first.
- **Options:** `PP_UI_BUILD_TESTS` (default: on only as the top-level project), `PP_UI_WARNINGS_AS_ERRORS`
  (default ON, first-party targets only).
- **What it publishes** (cache values the apps read): `PP_LIB_UI_ROOT`, `PP_LIB_UI_INCLUDE`, `PP_UI_INCLUDE_DIR`,
  `PP_UI_SDL3_TARGET`, `PP_UI_SDL3_IMAGE_TARGET`.

CI's `consumer` job configures [`cmake/consumers/basic`](../cmake/consumers/basic/CMakeLists.txt), a project that adds
pp-cpp-sdl itself with SDL's renderer on and then this repository, and builds `pp_ui_backend`.
