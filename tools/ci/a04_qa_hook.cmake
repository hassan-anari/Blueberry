# PH03-A04 (A-CORE) author hook for the A04 acceptance workflow. Includes the UNCHANGED QA delta hook from PR #41
# (qa/phase03/native-activation/qa_delta_hook.cmake, overlaid read-only by the workflow, never committed here) and adds
# ONE extra target built from the SAME unchanged QA source file: qa_e03_delta_create = qa_e03_delta.c compiled with
# QA_HAVE_A03=0, which runs exactly the D-1 phases "create" (first creation, no external observer) and "steady". The
# A03 build of the QA suite runs create_observe / steady / steady_observe (plus D-2..D-4). No QA file is modified.
include("${CMAKE_CURRENT_LIST_DIR}/../../qa/phase03/native-activation/qa_delta_hook.cmake")
if(NOT DEFINED _BB_A04_HOOK AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_BB_A04_HOOK 1)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY \"${CMAKE_SOURCE_DIR}\" CALL include \"${CMAKE_CURRENT_LIST_DIR}/a04_qa_create_target.cmake\")")
endif()
