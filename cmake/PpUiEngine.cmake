# Bootstrap the owned UI engine (formerly the pp-cpp-ui subdirectory project).
# Called from the repo root after vendors + product profile are applied.

function(pp_ui_add_engine)
  message(STATUS "pp-cpp-ui: configuring first-party UI engine")

  if(NOT PP_UI_INCLUDE_DIR)
    set(PP_UI_INCLUDE_DIR "${PP_UI_REPO_ROOT}/include")
  endif()
  set(PP_UI_INCLUDE_DIR "${PP_UI_INCLUDE_DIR}" CACHE PATH "pp-cpp-ui public include root" FORCE)

  # Export consumer-facing paths (replaces former rmlui/ root vars).
  set(PP_LIB_UI_ROOT "${PP_UI_REPO_ROOT}" CACHE PATH "pp-cpp-ui engine root" FORCE)
  set(PP_LIB_UI_INCLUDE "${PP_UI_INCLUDE_DIR}" CACHE PATH "Public headers (include/)" FORCE)

  # Product-fixed engine options (no upstream option matrix): plain variables, for the folders added below.
  set(UI_FONT_ENGINE "freetype")
  set(UI_LOTTIE_PLUGIN OFF)
  set(UI_SVG_PLUGIN ON)
  set(UI_LUA_BINDINGS OFF)
  set(UI_FONT_ENGINE_HARFBUZZ ON)
  set(UI_PRECOMPILED_HEADERS ON)
  set(UI_THIRDPARTY_CONTAINERS ON)
  set(UI_CUSTOM_RTTI OFF)
  set(UI_MATRIX_ROW_MAJOR OFF)
  set(UI_TRACY_PROFILING OFF)
  set(UI_CUSTOM_CONFIGURATION OFF)
  set(UI_HARFBUZZ_SAMPLE OFF)
  set(UI_SAMPLES OFF)
  set(BUILD_SHARED_LIBS OFF)

  set(UI_VERSION_RELEASE TRUE)
  set(UI_VERSION_SHORT "6.2")

  list(APPEND CMAKE_MODULE_PATH "${PP_UI_REPO_ROOT}/cmake/engine/Modules")

  include(GNUInstallDirs)
  include("${PP_UI_REPO_ROOT}/cmake/engine/Utilities.cmake")
  include("${PP_UI_REPO_ROOT}/cmake/engine/RuntimeUtilities.cmake")
  setup_binary_output_directories()
  setup_runtime_dependency_set_arg()

  foreach(_t IN ITEMS Freetype::Freetype lunasvg::lunasvg harfbuzz::harfbuzz)
    if(NOT TARGET ${_t})
      message(FATAL_ERROR "pp-cpp-ui: missing required target ${_t} (vendors)")
    endif()
  endforeach()
  message(STATUS "Found Freetype::Freetype - FreeType font engine enabled")
  message(STATUS "Found lunasvg::lunasvg - SVG plugin enabled")
  message(STATUS "Found harfbuzz::harfbuzz - HarfBuzz text shaping enabled")

  add_subdirectory("${PP_UI_REPO_ROOT}/src" "${CMAKE_CURRENT_BINARY_DIR}/src")

  if(NOT TARGET ui_engine)
    add_library(ui_engine INTERFACE)
    add_library(ui::engine ALIAS ui_engine)
    target_link_libraries(ui_engine INTERFACE ui_core ui_debugger)
    set_target_properties(ui_engine PROPERTIES EXPORT_NAME "ui")
  endif()

  if(PP_UI_BUILD_TESTS OR UI_TESTS)
    set(UI_SHELL ON)
    set(UI_BACKEND "SDL_GL3")
    set(UI_SDL_VERSION_MAJOR "3")
    include("${PP_UI_REPO_ROOT}/cmake/engine/BackendAutoSelection.cmake")
    include("${PP_UI_REPO_ROOT}/cmake/engine/DependenciesForBackends.cmake")
    include("${PP_UI_REPO_ROOT}/cmake/engine/DependenciesForShell.cmake")
    add_subdirectory(
      "${PP_UI_REPO_ROOT}/tests/support/reference_backends/all"
      "${CMAKE_CURRENT_BINARY_DIR}/tests/reference_backends")
    add_subdirectory(
      "${PP_UI_REPO_ROOT}/tests/support/shell"
      "${CMAKE_CURRENT_BINARY_DIR}/tests/shell")
    add_subdirectory(
      "${PP_UI_REPO_ROOT}/tests/engine"
      "${CMAKE_CURRENT_BINARY_DIR}/tests/engine")
  endif()
endfunction()
