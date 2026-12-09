# PH06-H-QA01 (QA-owned, CI only): passed as -DCMAKE_PROJECT_INCLUDE to configure the UNMODIFIED repository root and add
# qa_prodtrust linked against the PRODUCTION package manager library bb_packages (no test trust).
if(NOT _BB_QA_ASR_INJECTED)
  set(_BB_QA_ASR_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa_targets.cmake]])")
endif()
