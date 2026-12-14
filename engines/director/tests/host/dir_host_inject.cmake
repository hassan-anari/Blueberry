# PH05-M-ADOPT01 (M-DIRECTOR, CI + local): passed as -DCMAKE_PROJECT_INCLUDE when configuring the UNMODIFIED repository
# root with BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON. After the root project is processed it adds the Director engine
# (engines/director, static library only) and dir_host, which links the REAL package manager in its test-trust build
# (bb_packages_testtrust), the REAL native host (bbf_core) and the REAL trust-gate adapter (src/app/bbf_pkg_gate.c,
# compiled in unchanged exactly as tests/packages does). Nothing in src/, include/ or the Core build is changed.
if(NOT _BB_DIR_HOST_INJECTED)
  set(_BB_DIR_HOST_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/dir_host_targets.cmake]])")
endif()
