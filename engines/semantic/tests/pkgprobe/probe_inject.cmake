# Test/CI only (PH06-J01). Passed as -DCMAKE_PROJECT_INCLUDE=<this file> when configuring the UNMODIFIED repository
# root, so no Core-owned CMake is edited. Adds sem_pkg_probe linked against the REAL package manager's test-trust build
# (bb_packages_testtrust, BB_BUILD_TESTS=ON). Same mechanism as phase06/asr engines/asr/tests/pkgprobe.
if(NOT _BB_SEM_PROBE_INJECTED)
  set(_BB_SEM_PROBE_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/probe_targets.cmake]])")
endif()
