# Test/CI only (PH06-J-MODEL01). Passed as -DCMAKE_PROJECT_INCLUDE=<this file> when configuring the UNMODIFIED repository
# root (BB_FETCH_DEPS=ON, BB_BUILD_TESTS=ON), so no Core- or D-owned CMake is edited (same mechanism as
# engines/semantic/tests/pkgprobe). Adds the svcprobe targets after the whole tree is configured.
if(NOT _BB_SEM_SVC_INJECTED)
  set(_BB_SEM_SVC_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/svc_targets.cmake]])")
endif()
