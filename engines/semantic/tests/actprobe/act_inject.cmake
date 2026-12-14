# PH06-SEM-ACT01 (TEST/CI only). Passed as -DCMAKE_PROJECT_INCLUDE=<this file> when configuring the UNMODIFIED repository
# root (BB_FETCH_DEPS=ON, BB_BUILD_TESTS=ON), like engines/semantic/tests/svcprobe/svc_inject.cmake. Adds the svcprobe
# targets (hosting test modules, fake runtime plugin) and the activation probe after the whole tree is configured.
if(NOT _BB_SEM_ACT_INJECTED)
  set(_BB_SEM_ACT_INJECTED 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/act_targets.cmake]])")
endif()
