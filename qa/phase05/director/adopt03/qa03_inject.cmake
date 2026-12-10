# PH05-M-QA03 (QA-owned): passed as -DCMAKE_PROJECT_INCLUDE when configuring the UNMODIFIED candidate tree (9ee3102, or the
# runner-local merge of 9ee3102 into baseline 21c995f5) with BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON. Adds qa03_probe after
# the root project is processed. Nothing in src/, include/, engines/ or the Core build is changed; no engine source is
# compiled: the engine is only the canonical packaged bb_director.dll.
if(NOT _BB_QA03_INJECTED)
  set(_BB_QA03_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa03_targets.cmake]])")
endif()
