# PH03-E03 QA hook (QA-owned). Injected with -DCMAKE_PROJECT_INCLUDE=<this file>; defers adding the independent suites
# until the root CMakeLists has defined every target, so no reviewed build file is edited.
if(NOT DEFINED _BB_QA_NATIVE_HOOK AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_BB_QA_NATIVE_HOOK 1)
  # deferred-call arguments are expanded when the call runs: bake the absolute path in now
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY \"${CMAKE_SOURCE_DIR}\" CALL include \"${CMAKE_CURRENT_LIST_DIR}/tests/qa_targets.cmake\")")
endif()
