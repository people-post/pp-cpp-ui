# FreeType + HarfBuzz + LunaSVG, with libpng and zlib for FreeType's colour emoji (Noto Color Emoji CBDT bitmaps).
# Each library's settings are defaults a consumer may set first (pp-specs cpp-source-layout CS015), plain variables
# that reach only these folders (CS018); a library the build already has is used as it is.

# A default for a library setting: the consumer's value when it set one, else this.
macro(pp_ui_default name value)
  if(NOT DEFINED ${name})
    set(${name} ${value})
  endif()
endmacro()

function(pp_ui_add_vendored_deps)
  set(_tp "${PP_UI_THIRD_PARTY_DIR}")
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)

  # FreeType: PNG and zlib (colour emoji), no HarfBuzz (this engine shapes with it itself), bzip2 or Brotli.
  pp_ui_default(FT_DISABLE_HARFBUZZ ON)
  pp_ui_default(FT_DISABLE_BZIP2 ON)
  pp_ui_default(FT_DISABLE_BROTLI ON)
  pp_ui_default(FT_REQUIRE_BROTLI OFF)
  pp_ui_default(FT_DISABLE_PNG OFF)
  pp_ui_default(FT_REQUIRE_PNG ON)
  pp_ui_default(FT_DISABLE_ZLIB OFF)
  pp_ui_default(FT_REQUIRE_ZLIB ON)

  # zlib is pp-cpp-third-party's (CS020), unless the build already has one. Its users' find_package(ZLIB) lands on it
  # through CMAKE_FIND_PACKAGE_REDIRECTS_DIR (pp-cpp-third-party writes the redirect for its own; for another, here).
  # Never a system zlib: on macOS find_package picks Homebrew dylibs a notarized app cannot load.
  if(NOT TARGET ZLIB::ZLIB AND NOT TARGET zlibstatic AND NOT TARGET zlib)
    pp_pin_make_available(pp-cpp-third-party)
  endif()
  if(TARGET zlibstatic)
    set(_pp_zlib_lib zlibstatic)
  elseif(TARGET zlib)
    set(_pp_zlib_lib zlib)
  else()
    set(_pp_zlib_lib ZLIB::ZLIB)
  endif()
  get_target_property(_pp_zlib_inc_list ${_pp_zlib_lib} INTERFACE_INCLUDE_DIRECTORIES)
  if(NOT _pp_zlib_inc_list)
    message(FATAL_ERROR "pp-cpp-ui: the zlib target ${_pp_zlib_lib} has no include directories")
  endif()
  string(REGEX REPLACE "\\$<BUILD_INTERFACE:([^>]*)>" "\\1" _pp_zlib_inc_list "${_pp_zlib_inc_list}")
  list(FILTER _pp_zlib_inc_list EXCLUDE REGEX "^\\$<")
  if(NOT EXISTS "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/zlib-config.cmake")
    file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/zlib-config.cmake"
         "set(ZLIB_FOUND TRUE)\nset(ZLIB_LIBRARIES ${_pp_zlib_lib})\nset(ZLIB_LIBRARY ${_pp_zlib_lib})\n"
         "set(ZLIB_INCLUDE_DIRS \"${_pp_zlib_inc_list}\")\nset(ZLIB_INCLUDE_DIR \"${_pp_zlib_inc_list}\")\n"
         "if(NOT TARGET ZLIB::ZLIB)\n  add_library(ZLIB::ZLIB ALIAS ${_pp_zlib_lib})\nendif()\n")
  endif()

  # libpng, static, nothing installed; built against that zlib.
  pp_ui_default(PNG_SHARED OFF)
  pp_ui_default(PNG_STATIC ON)
  pp_ui_default(PNG_TESTS OFF)
  pp_ui_default(PNG_TOOLS OFF)
  pp_ui_default(PNG_FRAMEWORK OFF)
  pp_ui_default(SKIP_INSTALL_ALL ON)
  if(MSVC AND NOT CMAKE_ASM_COMPILE_OBJECT)
    set(CMAKE_ASM_COMPILE_OBJECT
        "<CMAKE_C_COMPILER> <DEFINES> <INCLUDES> <FLAGS> /c /Fo<OBJECT> <SOURCE>")
  endif()
  if(NOT TARGET png_static AND NOT TARGET png_shared AND NOT TARGET png)
    add_subdirectory("${_tp}/libpng"
                     "${CMAKE_CURRENT_BINARY_DIR}/third_party/libpng" EXCLUDE_FROM_ALL)
  endif()
  if(TARGET png_static)
    set(_pp_png_lib png_static)
  elseif(TARGET png)
    set(_pp_png_lib png)
  else()
    message(FATAL_ERROR "pp-cpp-ui: vendored libpng target not found")
  endif()
  # libpng may find mismatched zlib headers: the zlib selected above.
  target_include_directories(${_pp_png_lib} BEFORE PRIVATE ${_pp_zlib_inc_list})
  target_link_libraries(${_pp_png_lib} PUBLIC ${_pp_zlib_lib})
  # FreeType's find_package(PNG) (and any later one in the build) lands on this libpng.
  if(NOT EXISTS "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/png-config.cmake")
    file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/png-config.cmake"
         "set(PNG_FOUND TRUE)\n"
         "set(PNG_INCLUDE_DIRS \"${_tp}/libpng\")\n"
         "set(PNG_LIBRARIES ${_pp_png_lib})\n"
         "set(PNG_LIBRARY ${_pp_png_lib})\n"
         "set(PNG_PNG_INCLUDE_DIR \"${_tp}/libpng\")\n"
         "if(NOT TARGET PNG::PNG)\n"
         "  add_library(PNG::PNG INTERFACE IMPORTED)\n"
         "  set_target_properties(PNG::PNG PROPERTIES\n"
         "    INTERFACE_INCLUDE_DIRECTORIES \"${_tp}/libpng\"\n"
         "    INTERFACE_LINK_LIBRARIES ${_pp_png_lib})\n"
         "endif()\n")
  endif()

  if(NOT TARGET Freetype::Freetype AND NOT TARGET freetype AND NOT TARGET freetype-interface)
    add_subdirectory("${_tp}/freetype"
                     "${CMAKE_CURRENT_BINARY_DIR}/third_party/freetype" EXCLUDE_FROM_ALL)
  endif()
  if(NOT TARGET Freetype::Freetype)
    if(TARGET freetype-interface)
      add_library(Freetype::Freetype ALIAS freetype-interface)
    elseif(TARGET freetype)
      add_library(Freetype::Freetype ALIAS freetype)
    else()
      message(FATAL_ERROR "pp-cpp-ui: FreeType target not found")
    endif()
  endif()

  if(NOT TARGET harfbuzz AND NOT TARGET harfbuzz::harfbuzz)
    pp_ui_default(HB_BUILD_UTILS OFF)
    pp_ui_default(HB_BUILD_SUBSET OFF)
    pp_ui_default(HB_HAVE_GLIB OFF)
    pp_ui_default(HB_HAVE_ICU OFF)
    pp_ui_default(HB_HAVE_GRAPHITE2 OFF)
    pp_ui_default(HB_HAVE_GOBJECT OFF)
    # On iOS, HarfBuzz CoreText needs HB_IOS (CoreText/CoreGraphics, not AppServices).
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS" OR PP_UI_IS_IOS)
      pp_ui_default(HB_IOS ON)
    endif()
    add_subdirectory("${_tp}/harfbuzz"
                     "${CMAKE_CURRENT_BINARY_DIR}/third_party/harfbuzz" EXCLUDE_FROM_ALL)
  endif()
  if(TARGET harfbuzz AND NOT TARGET harfbuzz::harfbuzz)
    add_library(harfbuzz::harfbuzz ALIAS harfbuzz)
  endif()

  if(NOT TARGET lunasvg AND NOT TARGET lunasvg::lunasvg)
    pp_ui_default(LUNASVG_BUILD_EXAMPLES OFF)
    # No scan of the system's font folders on the first text drawn (it read every font file the machine has, and
    # drew in whichever it found): an svg's text draws in the faces the program gives LunaSVG
    # (lunasvg_add_font_face_from_data / _from_file), the same on every machine, or not at all.
    pp_ui_default(LUNASVG_DISABLE_LOAD_SYSTEM_FONTS ON)
    pp_ui_default(PLUTOVG_BUILD_EXAMPLES OFF)
    add_subdirectory("${_tp}/lunasvg"
                     "${CMAKE_CURRENT_BINARY_DIR}/third_party/lunasvg" EXCLUDE_FROM_ALL)
  endif()
endfunction()

# --- SDL3 + SDL3_image (idempotent when parent already defined targets) ---

function(pp_ui_add_sdl_deps)
  # SDL is pp-cpp-sdl's (pp-specs cpp-source-layout CS022): SDL3 and SDL3_image with pp's patches and settings. A
  # build that added pp-cpp-sdl itself keeps it; any other SDL3 is refused, since it would lack the patches.
  if(TARGET SDL3::SDL3)
    get_target_property(_pp_ui_sdl_real SDL3::SDL3 ALIASED_TARGET)
    if(NOT _pp_ui_sdl_real)
      set(_pp_ui_sdl_real SDL3::SDL3)
    endif()
    get_target_property(_pp_ui_sdl_src ${_pp_ui_sdl_real} SOURCE_DIR)
    if(NOT EXISTS "${_pp_ui_sdl_src}/../docs/PATCHES.md")
      message(FATAL_ERROR "pp-cpp-ui: the build already has an SDL3 (from ${_pp_ui_sdl_src}) that is not "
                          "pp-cpp-sdl's. pp-cpp-ui needs pp's SDL: add pp-cpp-sdl instead, with SDL's options set first.")
    endif()
    message(STATUS "pp-cpp-ui: using the build's pp-cpp-sdl")
  else()
    pp_pin_make_available(pp-cpp-sdl)
  endif()

  if(TARGET SDL3::SDL3-static)
    set(_pp_ui_sdl3 SDL3::SDL3-static)
  elseif(TARGET SDL3::SDL3)
    set(_pp_ui_sdl3 SDL3::SDL3)
  elseif(TARGET SDL3-static)
    set(_pp_ui_sdl3 SDL3-static)
  elseif(TARGET SDL3)
    set(_pp_ui_sdl3 SDL3)
  else()
    message(FATAL_ERROR "pp-cpp-ui: SDL3 target not found")
  endif()

  if(TARGET SDL3_image::SDL3_image-static)
    set(_pp_ui_sdl3_image SDL3_image::SDL3_image-static)
  elseif(TARGET SDL3_image::SDL3_image)
    set(_pp_ui_sdl3_image SDL3_image::SDL3_image)
  else()
    message(FATAL_ERROR "pp-cpp-ui: SDL3_image target not found")
  endif()

  if(NOT TARGET SDL3::SDL3)
    add_library(SDL3::SDL3 ALIAS ${_pp_ui_sdl3})
  endif()
  if(NOT TARGET SDL3_image::SDL3_image)
    add_library(SDL3_image::SDL3_image ALIAS ${_pp_ui_sdl3_image})
  endif()

  # pp-cpp-ui backend find modules expect these version-independent aliases.
  if(NOT TARGET SDL::SDL)
    add_library(SDL_alias INTERFACE)
    add_library(SDL::SDL ALIAS SDL_alias)
    target_link_libraries(SDL_alias INTERFACE ${_pp_ui_sdl3})
    target_compile_definitions(SDL_alias INTERFACE UI_SDL_VERSION_MAJOR=3)
  endif()
  if(NOT TARGET SDL_image::SDL_image)
    add_library(SDL_image_alias INTERFACE)
    add_library(SDL_image::SDL_image ALIAS SDL_image_alias)
    target_link_libraries(SDL_image_alias INTERFACE ${_pp_ui_sdl3_image})
  endif()

  set(PP_UI_SDL3_TARGET "${_pp_ui_sdl3}" CACHE STRING "SDL3 CMake target from pp-cpp-ui" FORCE)
  set(PP_UI_SDL3_IMAGE_TARGET "${_pp_ui_sdl3_image}" CACHE STRING "SDL3_image CMake target from pp-cpp-ui" FORCE)
endfunction()
