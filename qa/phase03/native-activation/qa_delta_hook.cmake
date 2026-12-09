# PH03-E03-DELTA QA hook (QA-owned). Injected with -DCMAKE_PROJECT_INCLUDE=<this file>. Defers, until the root
# CMakeLists has defined every target: (1) the ORIGINAL independent suites, unchanged (tests/qa_targets.cmake, the same
# file qa_hook.cmake includes); (2) a QA-generated strict copy of them (delta/strict_targets.cmake); (3) the delta
# checks (delta/delta_targets.cmake). No reviewed build file is edited.
if(NOT DEFINED _BB_QA_DELTA_HOOK AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_BB_QA_DELTA_HOOK 1)
  foreach(_f tests/qa_targets.cmake delta/strict_targets.cmake delta/delta_targets.cmake)
    cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY \"${CMAKE_SOURCE_DIR}\" CALL include \"${CMAKE_CURRENT_LIST_DIR}/${_f}\")")
  endforeach()
endif()
