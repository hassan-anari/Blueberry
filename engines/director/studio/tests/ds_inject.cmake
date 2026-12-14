# PH05-DS-I01 (CI + local): passed as -DCMAKE_PROJECT_INCLUDE when configuring the repository root with BB_FETCH_DEPS=ON
# and BB_BUILD_TESTS=ON, in EITHER configuration:
#   -DBB_ENG_DIRECTOR_STUDIO=ON  -> ds_lifecycle engineering   (candidate admitted: full DS-03/04/05 suite)
#   (default OFF)                -> ds_lifecycle baseline      (shared baseline: director_view@1 must be refused)
# It adds the test executables after the root project is processed; nothing in src/ or include/ is changed by it.
if(NOT _BB_DS_INJECTED)
  set(_BB_DS_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/ds_targets.cmake]])")
endif()
