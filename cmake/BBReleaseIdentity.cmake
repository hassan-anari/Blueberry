# PH09-REL-I01 release identity + reproducible-build flags. Owner: PH09 release engineering.
# BB_BUILD_ID = "b" + first 16 hex of SHA-256 over the build recipe: source SHA, distribution version, build type,
# configuration switches, the pinned dependency lock and the locked toolchain list. Two builds of the same recipe get
# the same id (rebuild comparison); the CI run id is provenance evidence, never compiled in.
if(NOT BB_RELEASE_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-[0-9A-Za-z.-]+)?$")
  message(FATAL_ERROR "BB_RELEASE_VERSION must be canonical SemVer without build metadata (got '${BB_RELEASE_VERSION}')")
endif()
file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BBDepsLock.cmake _bb_deps_lock_sha)
set(_bb_tc_lock ${CMAKE_CURRENT_SOURCE_DIR}/tools/ci/msys2-ucrt64.lock)
if(EXISTS ${_bb_tc_lock})
  file(SHA256 ${_bb_tc_lock} _bb_tc_lock_sha)
else()
  set(_bb_tc_lock_sha none)
endif()
set(_bb_recipe "source=${BB_SOURCE_SHA};release=${BB_RELEASE_VERSION};type=${CMAKE_BUILD_TYPE};fetch=${BB_FETCH_DEPS};asserts=${BB_ASSERTS};fi=${BB_FAULT_INJECTION};repro=${BB_REPRODUCIBLE};deps=${_bb_deps_lock_sha};toolchain=${_bb_tc_lock_sha};c=${CMAKE_C_COMPILER_ID}-${CMAKE_C_COMPILER_VERSION}")
string(SHA256 _bb_recipe_sha "${_bb_recipe}")
string(SUBSTRING "${_bb_recipe_sha}" 0 16 _bb_id16)
set(BB_BUILD_ID "b${_bb_id16}")
message(STATUS "PH09 release identity: version=${BB_RELEASE_VERSION} build_id=${BB_BUILD_ID}")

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
