# PH05-M-QA02 (QA-owned, CI only): passed as -DCMAKE_PROJECT_INCLUDE when configuring the UNMODIFIED tested revision 757e2da
# (BB_BUILD_TESTS=ON for bb_packages_testtrust); adds qa_delta_pm after the root has been processed.
if(NOT _BB_QA_DELTA_INJECTED)
  set(_BB_QA_DELTA_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/pm_targets.cmake]])")
endif()
