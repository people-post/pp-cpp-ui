# Agent guide

`pp-cpp-ui` owns the UI engine and SDL/OpenGL backends consumed by apps.
Read `docs/SRC_LAYOUT.md` and `docs/PROVENANCE.md` for module boundaries and upstream history.

- Public UI headers: `include/ui/`; implementation: `src/`.
- Platform/render integration: `src/platform/`, `src/render/`. SDL (and its camera drivers) is pp-cpp-sdl, pinned in
  `cmake/PpPins.cmake`; zlib is pp-cpp-third-party.
- Module tests: `src/*/tests/`, registered in each module's CMake file; shared harness: `tests/`.
- Keep vendored changes focused and document their reason and upstream source.
- Format C/C++ with `./scripts/check_format.sh --fix` (clang-format 23.1.5 exactly); CI checks every first-party file.
- Local app builds may consume this checkout directly; preserve unrelated edits and
  report any local dependency change that still needs a released dependency pin.

Build/tests: `cmake -S . -B build` (tests are on at the top level), then build `pp_ui_backend` and `ui_unit_tests`.
