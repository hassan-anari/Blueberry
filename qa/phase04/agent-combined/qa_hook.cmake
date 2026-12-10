# PH04-AB-QA03 (owner: E-QA). Mounted with -DCMAKE_PROJECT_INCLUDE=<this file> on the exact reviewed source; adds QA
# targets after the project's own targets exist. The reviewed tree is not modified.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR AND NOT QA03_HOOKED)
  set(QA03_HOOKED ON)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa_targets.cmake]])")
endif()
