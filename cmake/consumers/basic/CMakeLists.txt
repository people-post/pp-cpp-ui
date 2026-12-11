# A project outside pp that adds pp-cpp-ui's root (docs/BUILD.md) after adding pp's SDL itself with a setting of its
# own (SDL's 2D renderer on), as such a project would (pp-specs cpp-source-layout CS015, CS019). CI configures it and
# builds pp_ui_backend: ui reuses that SDL, builds none of its tests, and forces nothing into the cache.
#
#   cmake -S cmake/consumers/basic -B build-consumer [-DPP_CPP_UI_DIR=<checkout>]

cmake_minimum_required(VERSION 3.24)
project(pp_ui_consumer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# pp's SDL, added by the consumer with its own setting.
set(SDL_RENDER ON)
include(FetchContent)
FetchContent_Declare(pp_cpp_sdl GIT_REPOSITORY https://github.com/people-post/pp-cpp-sdl.git GIT_TAG v1.0.0)
FetchContent_MakeAvailable(pp_cpp_sdl)
get_target_property(_consumer_sdl SDL3::SDL3 ALIASED_TARGET)
get_target_property(_consumer_sdl_dir ${_consumer_sdl} SOURCE_DIR)

get_filename_component(_default_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(PP_CPP_UI_DIR "${_default_dir}" CACHE PATH "The pp-cpp-ui checkout to add")
add_subdirectory("${PP_CPP_UI_DIR}" pp-cpp-ui)

if(TARGET ui_unit_tests)
  message(FATAL_ERROR "pp-cpp-ui built its tests inside another project's build")
endif()
get_target_property(_ui_sdl SDL3::SDL3 ALIASED_TARGET)
get_target_property(_ui_sdl_dir ${_ui_sdl} SOURCE_DIR)
if(NOT _ui_sdl_dir STREQUAL _consumer_sdl_dir)
  message(FATAL_ERROR "pp-cpp-ui added a second SDL")
endif()
foreach(_forced UI_SVG_PLUGIN UI_BACKEND FT_DISABLE_HARFBUZZ HB_HAVE_ICU PNG_SHARED)
  if(DEFINED CACHE{${_forced}})
    get_property(_type CACHE ${_forced} PROPERTY TYPE)
    message(FATAL_ERROR "pp-cpp-ui put ${_forced} in the consumer's cache")
  endif()
endforeach()

add_custom_target(ui_from_consumer ALL DEPENDS pp_ui_backend)
