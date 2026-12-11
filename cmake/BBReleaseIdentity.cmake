# PH09-REL-I01 release version validation + reproducible-build flags. Owner: PH09 release engineering.
if(NOT BB_RELEASE_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-[0-9A-Za-z.-]+)?$")
  message(FATAL_ERROR "BB_RELEASE_VERSION must be canonical SemVer without build metadata (got '${BB_RELEASE_VERSION}')")
endif()
# BB_BUILD_ID itself is computed by cmake/BBBuildIdentity.cmake once every configuration switch is known (after the
# owner subdirectories), PH09-REL-I02.

# Reproducible binaries: no build paths in objects (debug info / __FILE__), no PE link timestamp. Release + GNU only.
if(BB_REPRODUCIBLE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  add_compile_options(-ffile-prefix-map=${CMAKE_SOURCE_DIR}=src -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)
  if(BB_DEPS_DIR)
    add_compile_options(-ffile-prefix-map=${BB_DEPS_DIR}=deps)
  endif()
  if(MINGW)
    add_link_options(-Wl,--no-insert-timestamp)
  endif()
endif()
