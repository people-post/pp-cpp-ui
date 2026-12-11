# pp-cpp-ui's pin list: the repositories it builds against, at one release tag each (pp-specs cpp-source-layout
# CS016). A build that pinned one of these first keeps its own tag; -D<PREFIX>_GIT_TAG=… overrides one tag,
# -D<PREFIX>_SOURCE_DIR=… one repository's source, -DPP_SIBLINGS_DIR=.. all of them.

# PpFetchPin: pp-cpp-common v1.10.0 (the copy in cmake/ is that tag's file, checked in CI)
include(PpFetchPin)

#      repo                 tag            used by
pp_pin(pp-cpp-sdl           TAG v1.0.0)    # SDL3 and SDL3_image with pp's patches: the platform backend
pp_pin(pp-cpp-third-party   TAG v1.0.0)    # zlib, for FreeType and libpng
