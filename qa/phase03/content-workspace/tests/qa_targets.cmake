# PH03-W-QA01 (QA-owned). Registered by the QA workflow through a RUNNER-LOCAL include appended to a scratch copy of
# tests/ui/CMakeLists.txt; the committed reviewed tree is never edited (the workflow verifies `git diff --exit-code`
# on every reviewed path before and after). Mirrors the reviewed test_ui_content registration.
if(BB_STORAGE_REAL)
  set(_qa_dir ${CMAKE_SOURCE_DIR}/qa/phase03/content-workspace/tests)
  bb_add_test(qa_w01_content ui ${_qa_dir}/qa_w01_content.c)
  target_include_directories(qa_w01_content PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(qa_w01_content PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work" QA_EVIDENCE="${CMAKE_BINARY_DIR}/qa-evidence")
  target_link_libraries(qa_w01_content PRIVATE cui::cui bb_dep_cjson)
  set_tests_properties(qa_w01_content PROPERTIES TIMEOUT 600)
endif()
