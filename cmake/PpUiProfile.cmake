# Fixed pp-cpp-ui embedding profile for People Post C++ apps: the engine's options, as plain variables in this
# repository's directory (a macro: they reach the folders it adds, never the consumer's cache; pp-specs
# cpp-source-layout CS018).

macro(pp_ui_apply_profile)
  message(STATUS "pp-cpp-ui: configuring pp-cpp-ui fork")

  set(BUILD_SHARED_LIBS OFF)
  set(UI_SAMPLES OFF)
  set(BUILD_TESTING OFF)
  set(UI_LOTTIE_PLUGIN OFF)
  set(UI_SVG_PLUGIN ON)
  set(UI_LUA_BINDINGS OFF)
  set(UI_FONT_ENGINE_HARFBUZZ ON)

  if(PP_UI_BUILD_TESTS)
    set(UI_TESTS ON)
    # Force SDL_GL3 so CI/Linux never auto-selects GLFW.
    set(UI_BACKEND SDL_GL3)
    set(UI_SDL_VERSION_MAJOR "3")
  elseif(NOT UI_TESTS)
    set(UI_TESTS OFF)
  endif()
endmacro()
