# Test/CI only. Passed as -DCMAKE_PROJECT_INCLUDE=<this file> when configuring the UNMODIFIED repository root, so the
# root CMakeLists.txt (A-owned) is not edited. After the root directory has been processed (all targets exist), adds
# asr_pkg_probe linked against the REAL package manager's test-trust build (bb_packages_testtrust, BB_BUILD_TESTS=ON).
if(NOT _BB_ASR_PROBE_INJECTED)
  set(_BB_ASR_PROBE_INJECTED 1)
  # bake the path now: variable references in a deferred call are evaluated when it runs
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/probe_targets.cmake]])")
endif()
