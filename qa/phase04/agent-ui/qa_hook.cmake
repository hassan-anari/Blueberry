# PH04-L-QA01: passed as -DCMAKE_PROJECT_INCLUDE=<this file>. Defers include(qa_targets.cmake) to the end of the
# top-level CMakeLists.txt so the reviewed targets (bb_ui, bb_agent, bb_agent_fixture) exist. Changes no reviewed file.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR AND NOT QA_PH04_AGENT_UI_HOOKED)
  set(QA_PH04_AGENT_UI_HOOKED ON)
  # the path is expanded now (a deferred call would expand CMAKE_CURRENT_LIST_DIR at execution time)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa_targets.cmake]])")
endif()
