# PH05-M02 F2/F3/F8 (M-DIRECTOR, CI only): passed as -DCMAKE_PROJECT_INCLUDE when configuring the UNMODIFIED repository
# root with BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON (the real package manager in its test-trust build); adds dir_pm after the
# root project has been processed. Nothing in src/packages or the Core is changed.
if(NOT _BB_DIR_PM_INJECTED)
  set(_BB_DIR_PM_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/dir_pm_targets.cmake]])")
endif()
