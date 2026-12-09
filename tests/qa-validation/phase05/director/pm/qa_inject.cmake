# PH05-M-QA01 (QA-owned, CI only): passed as -DCMAKE_PROJECT_INCLUDE when configuring the UNMODIFIED repository root
# (BB_BUILD_TESTS=ON for bb_packages_testtrust); adds qa_dir_pm after the root has been processed.
if(NOT _BB_QA_DIR_INJECTED)
  set(_BB_QA_DIR_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa_targets.cmake]])")
endif()
