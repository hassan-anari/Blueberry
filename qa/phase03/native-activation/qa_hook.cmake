# PH03-E03 QA hook (QA-owned). Injected with -DCMAKE_PROJECT_INCLUDE=<this file>; defers adding the independent suites
# until the root CMakeLists has defined every target, so no reviewed build file is edited.
if(NOT DEFINED _BB_QA_NATIVE_HOOK AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_BB_QA_NATIVE_HOOK 1)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL add_subdirectory
    ${CMAKE_CURRENT_LIST_DIR}/tests ${CMAKE_BINARY_DIR}/qa-native-activation)
endif()
